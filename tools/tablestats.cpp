// Per table outcome counts for the moving phase, as CSV, read from the packed tables.
// Only canonical slots are counted, so symmetric copies don't skew the numbers.

#include <morris/packed.hpp>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <thread>
#include <vector>

using namespace morris;

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "data/packed";
  std::printf("us,them,positions,wins,draws,losses,longest_win\n");
  for (int nu = 3; nu <= 9; ++nu) {
    for (int nt = 3; nt <= 9; ++nt) {
      const std::string path = (std::filesystem::path(dir) / moving_table_name(nu, nt)).string();
      const PackedTable table(path);
      const Subspace sub(nu, nt);

      std::atomic<std::uint64_t> next{0}, positions{0}, wins{0}, draws{0}, losses{0};
      std::atomic<int> longest{0};
      std::vector<std::thread> pool;
      for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency()); ++t) {
        pool.emplace_back([&] {
          std::vector<Value> block;
          std::uint64_t p = 0, w = 0, d = 0, l = 0;
          int lw = 0;
          for (std::uint64_t b; (b = next.fetch_add(1)) < table.blocks();) {
            table.read_block(b, block);
            const std::uint64_t base = b * kPackBlock;
            for (std::size_t i = 0; i < block.size(); ++i) {
              Bits us, them;
              sub.position_at(base + i, us, them);
              if (sub.index_of(us, them) != base + i) continue;
              ++p;
              const Value v = block[i];
              if (v == kDraw) ++d;
              else if (is_win(v)) ++w, lw = std::max(lw, plies(v));
              else ++l;
            }
          }
          positions += p, wins += w, draws += d, losses += l;
          for (int cur = longest; lw > cur && !longest.compare_exchange_weak(cur, lw);) {}
        });
      }
      for (auto& th : pool) th.join();
      std::printf("%d,%d,%llu,%llu,%llu,%llu,%d\n", nu, nt, (unsigned long long)positions.load(),
                  (unsigned long long)wins.load(), (unsigned long long)draws.load(),
                  (unsigned long long)losses.load(), longest.load());
      std::fflush(stdout);
    }
  }
  return 0;
}
