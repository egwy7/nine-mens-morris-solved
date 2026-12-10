#include <morris/packed.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace morris;
namespace fs = std::filesystem;

static bool same(const PackedTable& t, const std::vector<Value>& raw) {
  if (t.size() != raw.size()) return false;
  std::vector<Value> block;
  for (std::uint64_t b = 0; b < t.blocks(); ++b) {
    t.read_block(b, block);
    if (!std::equal(block.begin(), block.end(), raw.begin() + b * kPackBlock)) return false;
  }
  return true;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: pack <raw dir> <out dir> [--level N] [--verify]\n");
    return 1;
  }
  const fs::path in_dir = argv[1], out_dir = argv[2];
  int level = 19;
  bool verify = false;
  for (int i = 3; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--level") && i + 1 < argc)
      level = std::atoi(argv[++i]);
    else if (!std::strcmp(argv[i], "--verify"))
      verify = true;
  }
  fs::create_directories(out_dir);

  std::vector<fs::path> files;
  for (const auto& e : fs::directory_iterator(in_dir))
    if (e.path().extension() == ".bin") files.push_back(e.path());
  std::sort(files.begin(), files.end(),
            [](const fs::path& a, const fs::path& b) { return fs::file_size(a) < fs::file_size(b); });

  const auto start = std::chrono::steady_clock::now();
  std::uint64_t raw_total = 0, packed_total = 0, overflow_total = 0;
  int done = 0;
  for (const fs::path& f : files) {
    const fs::path out = out_dir / (f.stem().string() + ".mtb");
    std::vector<Value> raw(fs::file_size(f) / sizeof(Value));
    {
      std::ifstream in(f, std::ios::binary);
      in.read(reinterpret_cast<char*>(raw.data()), raw.size() * sizeof(Value));
      if (!in) {
        std::fprintf(stderr, "could not read %s\n", f.string().c_str());
        return 1;
      }
    }

    PackResult r;
    if (fs::exists(out)) {
      r.slots = raw.size();
      r.bytes = fs::file_size(out);
    } else {
      r = pack_table(raw, out.string(), level);
    }
    if (verify && !same(PackedTable(out.string()), raw)) {
      std::fprintf(stderr, "MISMATCH in %s\n", out.string().c_str());
      return 2;
    }
    raw_total += raw.size() * sizeof(Value);
    packed_total += r.bytes;
    overflow_total += r.overflow;
    ++done;
    const double secs =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("[%3d/%zu] %-28s %8.1f MB -> %7.1f MB%s  (total %.2f GB -> %.2f GB, %.0fs)\n", done,
                files.size(), f.filename().string().c_str(), raw.size() * 2 / 1e6, r.bytes / 1e6,
                verify ? " ok" : "", raw_total / 1e9, packed_total / 1e9, secs);
    std::fflush(stdout);
  }
  std::printf("\n%d tables, %.2f GB raw -> %.2f GB packed, %llu overflow values\n", done,
              raw_total / 1e9, packed_total / 1e9, (unsigned long long)overflow_total);
  return 0;
}
