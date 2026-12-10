#include <morris/tablebase.hpp>

#include <cstdio>
#include <random>
#include <unordered_map>

#include "check.hpp"

using namespace morris;

// Solves the placement phase again by plain memoized recursion from each
// position, without any of the indexing, and compares.
class Search {
 public:
  explicit Search(const MovingTablebase& moving) : moving_(moving) {}

  Value value(const Position& p) {
    if (p.us_total() < 3) return from_plies(0);
    if (p.us_hand == 0 && p.them_hand == 0) return moving_.lookup(p.us, p.them);
    Canonical c = canonicalize(p.us, p.them);
    const std::uint64_t key = std::uint64_t{c.us} | std::uint64_t{c.them} << 24 |
                              std::uint64_t{p.us_hand} << 48 | std::uint64_t{p.them_hand} << 52;
    if (auto it = memo_.find(key); it != memo_.end()) return it->second;
    const Value v = value_from_children(p, [&](const Position& child) { return value(child); });
    memo_.emplace(key, v);
    return v;
  }

 private:
  const MovingTablebase& moving_;
  std::unordered_map<std::uint64_t, Value> memo_;
};

static const char* describe(Value v) {
  static char buf[32];
  if (v == kDraw) return "draw";
  std::snprintf(buf, sizeof buf, "%s in %d plies", is_win(v) ? "win" : "loss", plies(v));
  return buf;
}

static void check_game(const MovingTablebase& moving, int pieces) {
  PlacingTablebase placing(moving, pieces);
  placing.solve();
  CHECK_EQ(placing.verify(), 0);

  Search search(moving);
  const Value root = placing.lookup(placing.start());
  CHECK_EQ(search.value(placing.start()), root);
  std::printf("%d pieces a side: start position is a %s\n", pieces, describe(root));

  std::mt19937 rng(pieces);
  int compared = 0;
  placing.for_each_table([&](int hu, int ht, int, int, const PlacingTablebase::Table& t) {
    for (int k = 0; k < 300; ++k) {
      const std::uint64_t i = rng() % t.v.size();
      Bits us, them;
      t.sub.position_at(i, us, them);
      const Position p{us, them, static_cast<std::uint8_t>(hu), static_cast<std::uint8_t>(ht)};
      CHECK_EQ(search.value(p), t.v[i]);
      ++compared;
    }
  });
  CHECK(compared > 0);
}

int main() {
  MovingTablebase moving;
  moving.solve_pair(3, 3);
  moving.solve_pair(3, 4);
  moving.solve_pair(4, 4);
  check_game(moving, 3);
  check_game(moving, 4);
  return finish();
}
