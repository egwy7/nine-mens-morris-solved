#include <morris/index.hpp>
#include <morris/placing.hpp>
#include <morris/position.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace morris;

// positions up to symmetry, by Burnside: the average number of colorings each symmetry fixes
static std::uint64_t classes(int nu, int nt) {
  std::uint64_t total = 0;
  for (int s = 0; s < kSymmetries; ++s) {
    std::vector<int> cycles;
    std::vector<bool> seen(kPoints);
    for (int sq = 0; sq < kPoints; ++sq) {
      int len = 0;
      for (int x = sq; !seen[x]; x = kSymPerm[s][x]) seen[x] = true, ++len;
      if (len) cycles.push_back(len);
    }
    std::vector<std::vector<std::uint64_t>> ways(nu + 1, std::vector<std::uint64_t>(nt + 1));
    ways[0][0] = 1;
    for (int len : cycles) {
      auto next = ways;
      for (int a = 0; a <= nu; ++a)
        for (int b = 0; b <= nt; ++b) {
          if (a + len <= nu) next[a + len][b] += ways[a][b];
          if (b + len <= nt) next[a][b + len] += ways[a][b];
        }
      ways = next;
    }
    total += ways[nu][nt];
  }
  return total / kSymmetries;
}

int main() {
  std::printf("%3s %3s %16s %16s %8s\n", "us", "them", "slots", "raw", "ratio");
  std::uint64_t total_slots = 0, total_raw = 0, total_classes = 0;
  for (int nu = 3; nu <= 9; ++nu) {
    for (int nt = 3; nt <= 9; ++nt) {
      Subspace sub(nu, nt);
      std::uint64_t raw = binom(kPoints, nu) * binom(kPoints - nu, nt);
      std::printf("%3d %3d %16llu %16llu %8.3f\n", nu, nt, (unsigned long long)sub.size(),
                  (unsigned long long)raw, double(raw) / double(sub.size()));
      total_slots += sub.size();
      total_raw += raw;
      total_classes += classes(nu, nt);
    }
  }
  std::printf("\nmoving phase: %llu slots, %llu raw positions\n",
              (unsigned long long)total_slots, (unsigned long long)total_raw);
  std::printf("distinct up to symmetry: %llu\n", (unsigned long long)total_classes);
  std::printf("WDL at 2 bits/slot: %.2f GB\n", total_slots / 4.0 / 1e9);
  std::printf("DTM at 1 byte/slot: %.2f GB\n", total_slots / 1e9);

  std::printf("\n%5s %5s %6s %16s %16s\n", "hand", "hand", "tables", "slots", "largest");
  std::uint64_t placing_total = 0, placing_largest = 0, placing_classes = 0;
  for (int s = 1; s <= 2 * kPiecesPerSide; ++s) {
    const auto [hu, ht] = placing_level(s);
    std::uint64_t level = 0, largest = 0;
    int tables = 0;
    for (int nu = 0; nu <= kPiecesPerSide; ++nu)
      for (int nt = 0; nt <= kPiecesPerSide; ++nt) {
        if (!placing_table_valid(kPiecesPerSide, hu, ht, nu, nt)) continue;
        const std::uint64_t n = Subspace(nu, nt).size();
        level += n;
        placing_classes += classes(nu, nt);
        largest = std::max(largest, n);
        ++tables;
      }
    std::printf("%5d %5d %6d %16llu %16llu\n", hu, ht, tables, (unsigned long long)level,
                (unsigned long long)largest);
    placing_total += level;
    placing_largest = std::max(placing_largest, largest);
  }
  std::printf("\nplacing phase: %llu slots, largest table %llu\n",
              (unsigned long long)placing_total, (unsigned long long)placing_largest);
  std::printf("distinct up to symmetry: %llu\n", (unsigned long long)placing_classes);
  std::printf("all tables at 2 bytes/slot: %.1f GB\n",
              (total_slots + placing_total) * 2.0 / 1e9);
  return 0;
}
