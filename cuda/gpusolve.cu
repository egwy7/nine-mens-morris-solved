#include <morris/index.hpp>
#include <morris/value.hpp>

#include <algorithm>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "device.cuh"

namespace fs = std::filesystem;
namespace g = morris::gpu;
using morris::Value;
using morris::kDraw;

#define CUDA_CHECK(expr)                                                       \
  do {                                                                         \
    cudaError_t err_ = (expr);                                                 \
    if (err_ != cudaSuccess) {                                                 \
      std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__,                  \
                   cudaGetErrorString(err_));                                  \
      std::exit(1);                                                            \
    }                                                                          \
  } while (0)

__global__ void sweep_kernel(int nu, int nt, g::u64 n, int k, unsigned long long* changed) {
  Value* v = g::d_table[nu][nt];
  unsigned long long local = 0;
  const g::u64 stride = static_cast<g::u64>(gridDim.x) * blockDim.x;
  for (g::u64 i = static_cast<g::u64>(blockIdx.x) * blockDim.x + threadIdx.x; i < n; i += stride) {
    if (v[i] != kDraw) continue;
    g::Bits us, them;
    g::position_at(i, nu, nt, us, them);

    Value next = kDraw;
    if (k == 0) {
      if (!g::for_each_child(us, them, [](g::Bits, g::Bits) { return true; }))
        next = morris::from_plies(0);
    } else {
      bool all_children_win = true, win = false;
      const bool any = g::for_each_child(us, them, [&](g::Bits cu, g::Bits ct) {
        const Value cv = g::lookup(cu, ct);
        if (cv == kDraw || morris::plies(cv) > k - 1) {
          all_children_win = false;
          return false;
        }
        if (morris::is_loss(cv)) {
          win = true;
          return true;
        }
        return false;
      });
      if (any && (win || all_children_win)) next = morris::from_plies(k);
    }
    if (next != kDraw) {
      v[i] = next;
      ++local;
    }
  }
  if (local) atomicAdd(changed, local);
}

__global__ void verify_kernel(int nu, int nt, g::u64 n, int, unsigned long long* bad) {
  const Value* v = g::d_table[nu][nt];
  unsigned long long local = 0;
  const g::u64 stride = static_cast<g::u64>(gridDim.x) * blockDim.x;
  for (g::u64 i = static_cast<g::u64>(blockIdx.x) * blockDim.x + threadIdx.x; i < n; i += stride) {
    g::Bits us, them;
    g::position_at(i, nu, nt, us, them);
    int fastest_win = -1, slowest_loss = -1;
    bool any_draw = false;
    const bool any = g::for_each_child(us, them, [&](g::Bits cu, g::Bits ct) {
      const Value cv = g::lookup(cu, ct);
      if (cv == kDraw) {
        any_draw = true;
      } else if (morris::is_loss(cv)) {
        const int p = morris::plies(cv) + 1;
        if (fastest_win < 0 || p < fastest_win) fastest_win = p;
      } else {
        const int p = morris::plies(cv) + 1;
        if (p > slowest_loss) slowest_loss = p;
      }
      return false;
    });
    Value expected;
    if (!any)
      expected = morris::from_plies(0);
    else if (fastest_win >= 0)
      expected = morris::from_plies(fastest_win);
    else if (any_draw)
      expected = kDraw;
    else
      expected = morris::from_plies(slowest_loss);
    if (v[i] != expected) ++local;
  }
  if (local) atomicAdd(bad, local);
}

namespace {

struct Options {
  std::string data = "data/gpu";
  int max_total = 18;
  bool verify = false;
};

std::string file_name(int nu, int nt) {
  return "moving_" + std::to_string(nu) + "_" + std::to_string(nt) + ".bin";
}

std::FILE* g_log = nullptr;

void say(const char* fmt, ...) {
  char buf[512];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, args);
  va_end(args);
  std::printf("%s\n", buf);
  std::fflush(stdout);
  if (g_log) {
    std::fprintf(g_log, "%s\n", buf);
    std::fflush(g_log);
  }
}

double seconds_since(std::chrono::steady_clock::time_point t) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

g::u64 table_size(int nu, int nt) { return morris::Subspace(nu, nt).size(); }

template <class T>
const T* device_copy(const std::vector<T>& host) {
  T* ptr = nullptr;
  CUDA_CHECK(cudaMalloc(&ptr, host.size() * sizeof(T)));
  CUDA_CHECK(cudaMemcpy(ptr, host.data(), host.size() * sizeof(T), cudaMemcpyHostToDevice));
  return ptr;
}

void upload_static_tables() {
  using morris::Bits;
  static_assert(sizeof(morris::kSymTable) == sizeof(g::d_sym));
  static_assert(sizeof(morris::detail::kBinom) == sizeof(g::d_binom));
  static_assert(sizeof(morris::kMillPartners) == sizeof(g::d_mill_partners));

  CUDA_CHECK(cudaMemcpyToSymbol(g::d_adjacent, morris::kAdjacent.data(), sizeof(g::d_adjacent)));
  CUDA_CHECK(cudaMemcpyToSymbol(g::d_mill_partners, morris::kMillPartners.data(),
                                sizeof(g::d_mill_partners)));
  CUDA_CHECK(cudaMemcpyToSymbol(g::d_mill_mask, morris::kMillMask.data(), sizeof(g::d_mill_mask)));
  CUDA_CHECK(cudaMemcpyToSymbol(g::d_sym, &morris::kSymTable, sizeof(g::d_sym)));
  CUDA_CHECK(cudaMemcpyToSymbol(g::d_binom, &morris::detail::kBinom, sizeof(g::d_binom)));

  const std::int32_t* ids[g::kMaxPieces + 1] = {};
  const Bits* reps[g::kMaxPieces + 1] = {};
  for (int k = 3; k <= g::kMaxPieces; ++k) {
    const auto& orbits = morris::set_orbits(k);
    ids[k] = device_copy(orbits.ids_by_rank());
    reps[k] = device_copy(orbits.reps());
  }
  CUDA_CHECK(cudaMemcpyToSymbol(g::d_orbit_id, ids, sizeof ids));
  CUDA_CHECK(cudaMemcpyToSymbol(g::d_orbit_rep, reps, sizeof reps));
}

bool read_table(const fs::path& path, std::vector<Value>& v, g::u64 n) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  v.resize(n);
  in.read(reinterpret_cast<char*>(v.data()), n * sizeof(Value));
  return static_cast<bool>(in) && in.peek() == EOF;
}

void write_table(const fs::path& path, const std::vector<Value>& v) {
  fs::path tmp = path;
  tmp += ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary);
    out.write(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(Value));
    if (!out) {
      say("error: could not write %s", tmp.string().c_str());
      std::exit(1);
    }
  }
  fs::rename(tmp, path);
}

struct Slot {
  int nu, nt;
  g::u64 n;
  Value* ptr;
};

class Solver {
 public:
  explicit Solver(Options opt) : opt_(std::move(opt)) {
    int sms = 0;
    CUDA_CHECK(cudaDeviceGetAttribute(&sms, cudaDevAttrMultiProcessorCount, 0));
    blocks_ = sms * 16;
    CUDA_CHECK(cudaMalloc(&counter_, sizeof(unsigned long long)));
  }

  void run() {
    for (int total = 6; total <= opt_.max_total; ++total)
      for (int a = 3; a <= g::kMaxPieces; ++a) {
        const int b = total - a;
        if (b < a || b > g::kMaxPieces) continue;
        if (fs::exists(path(a, b)) && fs::exists(path(b, a))) {
          say("skip %dv%d, already on disk", a, b);
          continue;
        }
        solve_pair(a, b);
      }
  }

 private:
  fs::path path(int nu, int nt) const { return fs::path(opt_.data) / file_name(nu, nt); }

  unsigned long long launch(void (*kernel)(int, int, g::u64, int, unsigned long long*),
                            const Slot& s, int k) {
    CUDA_CHECK(cudaMemset(counter_, 0, sizeof(unsigned long long)));
    kernel<<<blocks_, 256>>>(s.nu, s.nt, s.n, k, counter_);
    CUDA_CHECK(cudaGetLastError());
    CUDA_CHECK(cudaDeviceSynchronize());
    unsigned long long result = 0;
    CUDA_CHECK(cudaMemcpy(&result, counter_, sizeof result, cudaMemcpyDeviceToHost));
    return result;
  }

  void solve_pair(int a, int b) {
    const auto start = std::chrono::steady_clock::now();

    std::vector<Slot> own;
    for (auto [nu, nt] : {std::pair{a, b}, std::pair{b, a}}) {
      if (!own.empty() && nu == own[0].nu && nt == own[0].nt) continue;
      Slot s{nu, nt, table_size(nu, nt), nullptr};
      CUDA_CHECK(cudaMalloc(&s.ptr, s.n * sizeof(Value)));
      CUDA_CHECK(cudaMemset(s.ptr, 0, s.n * sizeof(Value)));
      own.push_back(s);
    }

    // a capture from (nu, nt) lands in (nt - 1, nu)
    std::vector<Slot> exits;
    int exits_longest = 0;
    for (const Slot& s : own) {
      const int cu = s.nt - 1, ct = s.nu;
      if (cu < 3) continue;
      std::vector<Value> host;
      if (!read_table(path(cu, ct), host, table_size(cu, ct))) {
        say("error: %s missing or wrong size", path(cu, ct).string().c_str());
        std::exit(1);
      }
      for (Value v : host)
        if (v != kDraw) exits_longest = std::max(exits_longest, morris::plies(v));
      exits.push_back(Slot{cu, ct, host.size(), const_cast<Value*>(device_copy(host))});
    }

    Value* ptrs[g::kMaxPieces + 1][g::kMaxPieces + 1] = {};
    for (const Slot& s : own) ptrs[s.nu][s.nt] = s.ptr;
    for (const Slot& s : exits) ptrs[s.nu][s.nt] = s.ptr;
    CUDA_CHECK(cudaMemcpyToSymbol(g::d_table, ptrs, sizeof ptrs));

    int longest = 0, sweeps = 0;
    for (int k = 0;; ++k) {
      unsigned long long changed = 0;
      for (const Slot& s : own) changed += launch(sweep_kernel, s, k);
      sweeps = k + 1;
      if (changed) longest = k;
      if (k % 25 == 0 && k > 0)
        say("  %dv%d sweep %d, %.0fs", a, b, k, seconds_since(start));
      if (changed == 0 && k > 0 && k > exits_longest) break;
    }
    const double solve_secs = seconds_since(start);

    std::string check = "";
    if (opt_.verify) {
      unsigned long long bad = 0;
      for (const Slot& s : own) bad += launch(verify_kernel, s, 0);
      check = bad ? ", VERIFY FAILED: " + std::to_string(bad) + " bad slots" : ", verified";
      if (bad) failed_ = true;
    }

    fs::create_directories(opt_.data);
    for (const Slot& s : own) {
      std::vector<Value> host(s.n);
      CUDA_CHECK(cudaMemcpy(host.data(), s.ptr, s.n * sizeof(Value), cudaMemcpyDeviceToHost));
      write_table(path(s.nu, s.nt), host);
    }
    for (const Slot& s : own) CUDA_CHECK(cudaFree(s.ptr));
    for (const Slot& s : exits) CUDA_CHECK(cudaFree(s.ptr));

    g::u64 slots = 0;
    for (const Slot& s : own) slots += s.n;
    say("solved %dv%d%s: %llu slots, %d sweeps, longest %d plies, %.1fs solve, %.1fs total%s", a, b,
        a != b ? (" + " + std::to_string(b) + "v" + std::to_string(a)).c_str() : "",
        (unsigned long long)slots, sweeps, longest, solve_secs, seconds_since(start),
        check.c_str());
    if (failed_) std::exit(2);
  }

  Options opt_;
  int blocks_ = 0;
  unsigned long long* counter_ = nullptr;
  bool failed_ = false;
};

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--data") && i + 1 < argc)
      opt.data = argv[++i];
    else if (!std::strcmp(argv[i], "--max-total") && i + 1 < argc)
      opt.max_total = std::atoi(argv[++i]);
    else if (!std::strcmp(argv[i], "--verify"))
      opt.verify = true;
    else {
      std::fprintf(stderr, "usage: gpusolve [--data DIR] [--max-total N] [--verify]\n");
      return 1;
    }
  }

  fs::create_directories(opt.data);
  g_log = std::fopen((fs::path(opt.data) / "log.txt").string().c_str(), "a");

  cudaDeviceProp prop{};
  CUDA_CHECK(cudaGetDeviceProperties(&prop, 0));
  say("gpu: %s, %.1f GB, %d SMs", prop.name, prop.totalGlobalMem / 1e9, prop.multiProcessorCount);

  const auto start = std::chrono::steady_clock::now();
  upload_static_tables();
  Solver(opt).run();
  say("all done in %.1fs", seconds_since(start));
  return 0;
}
