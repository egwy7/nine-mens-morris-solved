#include <morris/index.hpp>
#include <morris/placing.hpp>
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
    const Value next = g::moving_step(us, them, k);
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
    if (v[i] != g::moving_value(us, them)) ++local;
  }
  if (local) atomicAdd(bad, local);
}

// one pass is enough for placement: children are all one level down and already solved.
// check != 0 compares with what is stored instead of writing, and counts mismatches.
__global__ void placing_kernel(Value* v, int nu, int nt, g::u64 n, int ht, int check,
                               unsigned long long* bad) {
  unsigned long long local = 0;
  const g::u64 stride = static_cast<g::u64>(gridDim.x) * blockDim.x;
  for (g::u64 i = static_cast<g::u64>(blockIdx.x) * blockDim.x + threadIdx.x; i < n; i += stride) {
    g::Bits us, them;
    g::position_at(i, nu, nt, us, them);
    const Value value = g::placing_value(us, them, ht);
    if (!check)
      v[i] = value;
    else if (v[i] != value)
      ++local;
  }
  if (local) atomicAdd(bad, local);
}

namespace {

struct Options {
  std::string data = "data/gpu";
  int max_total = 18;
  int pieces = 9;
  bool verify = false;
};

std::string file_name(int nu, int nt) {
  return "moving_" + std::to_string(nu) + "_" + std::to_string(nt) + ".bin";
}

std::string placing_name(int hu, int ht, int nu, int nt) {
  return "placing_" + std::to_string(hu) + "_" + std::to_string(ht) + "_" + std::to_string(nu) +
         "_" + std::to_string(nt) + ".bin";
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
  for (int k = 0; k <= g::kMaxPieces; ++k) {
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

    if (opt_.pieces > 0) {
      for (int s = 1; s <= 2 * opt_.pieces; ++s) solve_placing_level(s);
      std::vector<Value> root;
      const int n = opt_.pieces;
      if (read_table(fs::path(opt_.data) / placing_name(n, n, 0, 0), root, 1)) {
        const Value v = root[0];
        if (v == kDraw)
          say("start position with %d pieces a side: draw", n);
        else
          say("start position with %d pieces a side: %s in %d plies", n,
              morris::is_win(v) ? "first player wins" : "first player loses", morris::plies(v));
      }
    }
  }

 private:
  void solve_placing_level(int s) {
    const auto start = std::chrono::steady_clock::now();
    const morris::PlacingLevel level = morris::placing_level(s);
    const int hu = level.hu, ht = level.ht;
    // children: the other side to move, holding ht, with hu - 1 left for us
    const int chu = ht, cht = hu - 1;
    const bool child_moving = chu == 0 && cht == 0;
    g::u64 slots = 0;
    int tables = 0;

    for (int nu = 0; nu <= opt_.pieces; ++nu) {
      for (int nt = 0; nt <= opt_.pieces; ++nt) {
        if (!morris::placing_table_valid(opt_.pieces, hu, ht, nu, nt)) continue;
        const fs::path out = fs::path(opt_.data) / placing_name(hu, ht, nu, nt);
        if (fs::exists(out)) continue;

        // placing without a capture gives (nt, nu + 1), with one gives (nt - 1, nu + 1)
        std::vector<Slot> children;
        for (int cu : {nt, nt - 1}) {
          const int ct = nu + 1;
          if (cu < 0 || cu + chu < 3) continue;
          const fs::path in = child_moving ? path(cu, ct)
                                           : fs::path(opt_.data) / placing_name(chu, cht, cu, ct);
          std::vector<Value> host;
          if (!read_table(in, host, table_size(cu, ct))) {
            say("error: %s missing or wrong size", in.string().c_str());
            std::exit(1);
          }
          children.push_back(Slot{cu, ct, host.size(), const_cast<Value*>(device_copy(host))});
        }

        Value* ptrs[g::kMaxPieces + 1][g::kMaxPieces + 1] = {};
        for (const Slot& c : children) ptrs[c.nu][c.nt] = c.ptr;
        CUDA_CHECK(cudaMemcpyToSymbol(g::d_table, ptrs, sizeof ptrs));

        Slot own{nu, nt, table_size(nu, nt), nullptr};
        CUDA_CHECK(cudaMalloc(&own.ptr, own.n * sizeof(Value)));
        run_placing(own, ht, 0);
        if (opt_.verify) {
          const unsigned long long bad = run_placing(own, ht, 1);
          if (bad) {
            say("VERIFY FAILED: placing %d/%d %dv%d, %llu bad slots", hu, ht, nu, nt, bad);
            std::exit(2);
          }
        }

        std::vector<Value> host(own.n);
        CUDA_CHECK(cudaMemcpy(host.data(), own.ptr, own.n * sizeof(Value), cudaMemcpyDeviceToHost));
        write_table(out, host);
        CUDA_CHECK(cudaFree(own.ptr));
        for (const Slot& c : children) CUDA_CHECK(cudaFree(c.ptr));
        slots += own.n;
        ++tables;
      }
    }
    if (tables)
      say("placing level %d/%d in hand: %d tables, %llu slots, %.1fs%s", hu, ht, tables,
          (unsigned long long)slots, seconds_since(start), opt_.verify ? ", verified" : "");
  }

  unsigned long long run_placing(const Slot& s, int ht, int check) {
    CUDA_CHECK(cudaMemset(counter_, 0, sizeof(unsigned long long)));
    placing_kernel<<<blocks_, 256>>>(s.ptr, s.nu, s.nt, s.n, ht, check, counter_);
    CUDA_CHECK(cudaGetLastError());
    CUDA_CHECK(cudaDeviceSynchronize());
    unsigned long long result = 0;
    CUDA_CHECK(cudaMemcpy(&result, counter_, sizeof result, cudaMemcpyDeviceToHost));
    return result;
  }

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
    else if (!std::strcmp(argv[i], "--pieces") && i + 1 < argc)
      opt.pieces = std::atoi(argv[++i]);
    else if (!std::strcmp(argv[i], "--verify"))
      opt.verify = true;
    else {
      std::fprintf(stderr,
                   "usage: gpusolve [--data DIR] [--max-total N] [--pieces N] [--verify]\n"
                   "  --pieces 0 skips the placement phase\n");
      return 1;
    }
  }
  if (opt.pieces > 0 && 2 * opt.pieces > opt.max_total) {
    std::fprintf(stderr, "--pieces %d needs the moving phase up to %d pieces (--max-total)\n",
                 opt.pieces, 2 * opt.pieces);
    return 1;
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
