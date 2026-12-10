#include <morris/value.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace morris;
namespace fs = std::filesystem;

struct Summary {
  std::uint64_t slots = 0, draws = 0, wins = 0, losses = 0, above_254 = 0;
  int longest = 0;
  std::array<std::uint64_t, 65536> histogram{};
};

static void scan(const fs::path& file, Summary& s) {
  std::ifstream in(file, std::ios::binary);
  std::vector<Value> buf(1 << 22);
  while (in) {
    in.read(reinterpret_cast<char*>(buf.data()), buf.size() * sizeof(Value));
    const std::size_t n = in.gcount() / sizeof(Value);
    for (std::size_t i = 0; i < n; ++i) {
      const Value v = buf[i];
      ++s.histogram[v];
      if (v == kDraw) {
        ++s.draws;
        continue;
      }
      if (is_win(v)) ++s.wins; else ++s.losses;
      s.longest = std::max(s.longest, plies(v));
      if (v > 254) ++s.above_254;
    }
    s.slots += n;
  }
}

static void print(const char* name, const Summary& s) {
  std::printf("%-8s %14llu slots  draws %5.1f%%  wins %5.1f%%  losses %5.1f%%  longest %d plies  values>254: %llu\n",
              name, (unsigned long long)s.slots, 100.0 * s.draws / s.slots, 100.0 * s.wins / s.slots,
              100.0 * s.losses / s.slots, s.longest, (unsigned long long)s.above_254);
}

int main(int argc, char** argv) {
  const fs::path dir = argc > 1 ? argv[1] : "data/full";
  static Summary moving, placing;
  for (const auto& entry : fs::directory_iterator(dir)) {
    const std::string name = entry.path().filename().string();
    if (entry.path().extension() != ".bin") continue;
    scan(entry.path(), name.rfind("moving_", 0) == 0 ? moving : placing);
  }
  print("moving", moving);
  print("placing", placing);

  int distinct = 0;
  for (int v = 0; v < 65536; ++v)
    if (moving.histogram[v] || placing.histogram[v]) ++distinct;
  std::printf("distinct values: %d\n", distinct);
  return 0;
}
