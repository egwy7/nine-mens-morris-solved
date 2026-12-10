#include <morris/packed.hpp>
#include <morris/tablebase.hpp>

#include <filesystem>
#include <random>

#include "check.hpp"

using namespace morris;
namespace fs = std::filesystem;

static void overflow_and_edges(const fs::path& dir) {
  std::mt19937 rng(7);
  std::vector<Value> v(3 * kPackBlock + 123);
  for (auto& x : v) x = static_cast<Value>(rng() % 5 == 0 ? rng() % 600 : 0);
  v[0] = 255;
  v[1] = 254;
  v.back() = 65535;
  const std::string path = (dir / "synthetic.mtb").string();
  PackResult r = pack_table(v, path, 3);
  CHECK_EQ(r.slots, v.size());
  CHECK(r.overflow > 0);

  PackedTable t(path);
  CHECK_EQ(t.size(), v.size());
  CHECK_EQ(t.blocks(), 4);
  for (std::uint64_t i = 0; i < v.size(); i += 1 + rng() % 7) CHECK_EQ(t.get(i), v[i]);
  for (std::uint64_t i = v.size(); i-- > v.size() - 300;) CHECK_EQ(t.get(i), v[i]);
}

static void run();

int main() {
  try {
    run();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "exception: %s\n", e.what());
    return 1;
  }
  return finish();
}

static void run() {
  const fs::path dir = fs::temp_directory_path() / "morris_test_packed";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  overflow_and_edges(dir);

  MovingTablebase moving;
  moving.solve_pair(3, 3);
  moving.solve_pair(3, 4);
  moving.solve_pair(4, 4);
  PlacingTablebase placing(moving, 4);
  placing.solve();

  for (auto [nu, nt] : {std::pair{3, 3}, std::pair{3, 4}, std::pair{4, 3}, std::pair{4, 4}})
    pack_table(moving.table(nu, nt).v, (dir / moving_table_name(nu, nt)).string(), 3);
  placing.for_each_table([&](int hu, int ht, int nu, int nt, const PlacingTablebase::Table& t) {
    pack_table(t.v, (dir / placing_table_name(hu, ht, nu, nt)).string(), 3);
  });

  PackedTablebase packed(dir.string(), 4);
  std::uint64_t compared = 0, bad = 0;
  for (auto [nu, nt] : {std::pair{3, 3}, std::pair{3, 4}, std::pair{4, 3}, std::pair{4, 4}}) {
    const auto& t = moving.table(nu, nt);
    for (std::uint64_t i = 0; i < t.v.size(); i += 3) {
      Bits us, them;
      t.sub.position_at(i, us, them);
      if (packed.lookup(Position{us, them, 0, 0}) != moving.lookup(us, them)) ++bad;
      ++compared;
    }
  }
  placing.for_each_table([&](int hu, int ht, int, int, const PlacingTablebase::Table& t) {
    for (std::uint64_t i = 0; i < t.v.size(); ++i) {
      Bits us, them;
      t.sub.position_at(i, us, them);
      const Position p{us, them, static_cast<std::uint8_t>(hu), static_cast<std::uint8_t>(ht)};
      if (packed.lookup(p) != placing.lookup(p)) ++bad;
      ++compared;
    }
  });
  CHECK_EQ(bad, 0);
  CHECK(compared > 100000);

  // the chosen move must be worth exactly what the position is worth
  const Choice first = best_move(packed, packed.start());
  CHECK(first.found);
  CHECK_EQ(first.value, placing.lookup(placing.start()));

  std::mt19937 rng(11);
  const auto& t44 = moving.table(4, 4);
  for (int k = 0; k < 2000; ++k) {
    Bits us, them;
    t44.sub.position_at(rng() % t44.v.size(), us, them);
    const Position p{us, them, 0, 0};
    const Choice c = best_move(packed, p);
    if (!c.found) {
      CHECK(is_lost(p));
      continue;
    }
    CHECK_EQ(c.value, moving.lookup(us, them));
  }
}
