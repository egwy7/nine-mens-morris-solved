#include <morris/tablebase.hpp>

#include <random>

#include "check.hpp"

using namespace morris;

// plain depth-limited search: exact plies if the game is decided within depth, else -1
static int search(const Position& p, int depth) {
  if (is_lost(p)) return 0;
  if (depth == 0) return -1;
  Move moves[kMaxMoves];
  const int n = generate_moves(p, moves);
  int fastest_win = -1, slowest_loss = -1;
  bool unknown = false;
  for (int i = 0; i < n; ++i) {
    const int r = search(apply_move(p, moves[i]), depth - 1);
    if (r < 0)
      unknown = true;
    else if (r % 2 == 0)
      fastest_win = fastest_win < 0 ? r + 1 : std::min(fastest_win, r + 1);
    else
      slowest_loss = std::max(slowest_loss, r + 1);
  }
  if (fastest_win >= 0) return fastest_win;
  if (unknown) return -1;
  return slowest_loss;
}

int main() {
  MovingTablebase tb;
  tb.solve_up_to(6);
  CHECK(tb.has(3, 3));
  CHECK_EQ(tb.verify(3, 3), 0);

  TableStats s = tb.stats(3, 3);
  CHECK_EQ(s.positions, s.wins + s.losses + s.draws);
  CHECK(s.wins > s.losses);

  CHECK_EQ(tb.lookup(bit(0) | bit(1), bit(5) | bit(6) | bit(7)), from_plies(0));

  const auto& t = tb.table(3, 3);
  std::mt19937 rng(9);
  constexpr int kDepth = 3;
  int decided = 0;
  for (int i = 0; i < 300; ++i) {
    std::uint64_t idx = rng() % t.v.size();
    Bits us, them;
    t.sub.position_at(idx, us, them);
    const Value v = t.v[idx];
    const int r = search(Position{us, them, 0, 0}, kDepth);
    if (v != kDraw && plies(v) <= kDepth) {
      CHECK_EQ(r, plies(v));
      ++decided;
    } else {
      CHECK_EQ(r, -1);
    }
  }
  CHECK(decided > 0);
  return finish();
}
