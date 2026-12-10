#include <morris/index.hpp>

#include <cstdint>
#include <cstdio>

using namespace morris;

int main() {
  std::printf("%3s %3s %16s %16s %8s\n", "us", "them", "slots", "raw", "ratio");
  std::uint64_t total_slots = 0, total_raw = 0;
  for (int nu = 3; nu <= 9; ++nu) {
    for (int nt = 3; nt <= 9; ++nt) {
      Subspace sub(nu, nt);
      std::uint64_t raw = binom(kPoints, nu) * binom(kPoints - nu, nt);
      std::printf("%3d %3d %16llu %16llu %8.3f\n", nu, nt, (unsigned long long)sub.size(),
                  (unsigned long long)raw, double(raw) / double(sub.size()));
      total_slots += sub.size();
      total_raw += raw;
    }
  }
  std::printf("\nmoving phase: %llu slots, %llu raw positions\n",
              (unsigned long long)total_slots, (unsigned long long)total_raw);
  std::printf("WDL at 2 bits/slot: %.2f GB\n", total_slots / 4.0 / 1e9);
  std::printf("DTM at 1 byte/slot: %.2f GB\n", total_slots / 1e9);
  return 0;
}
