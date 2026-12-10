#include <morris/position.hpp>

#include <cstdint>

#include "check.hpp"

using namespace morris;

static Bits squares(std::initializer_list<int> list) {
  Bits b = 0;
  for (int sq : list) b |= bit(sq);
  return b;
}

static std::uint64_t perft(const Position& p, int depth) {
  if (depth == 0) return 1;
  if (is_lost(p)) return 0;
  Move moves[kMaxMoves];
  int n = generate_moves(p, moves);
  if (depth == 1) return n;
  std::uint64_t total = 0;
  for (int i = 0; i < n; ++i) total += perft(apply_move(p, moves[i]), depth - 1);
  return total;
}

static void start_position() {
  Position p;
  Move moves[kMaxMoves];
  CHECK_EQ(generate_moves(p, moves), 24);
  CHECK(!is_lost(p));

  // nobody can close a mill before white's third piece
  CHECK_EQ(perft(p, 1), 24);
  CHECK_EQ(perft(p, 2), 24 * 23);
  CHECK_EQ(perft(p, 3), 24 * 23 * 22);
  CHECK_EQ(perft(p, 4), 24 * 23 * 22 * 21);
}

static void apply_swaps_sides() {
  Position p;
  Position c = apply_move(p, Move{-1, 4, -1});
  CHECK_EQ(c.us, Bits{0});
  CHECK_EQ(c.them, bit(4));
  CHECK_EQ(c.us_hand, 9);
  CHECK_EQ(c.them_hand, 8);
}

static int removals_for(const Position& p, int to) {
  Move moves[kMaxMoves];
  int n = generate_moves(p, moves);
  int count = 0;
  for (int i = 0; i < n; ++i)
    if (moves[i].to == to && moves[i].remove >= 0) ++count;
  return count;
}

static void removal_rules() {
  Position p{squares({0, 1}), squares({3, 4, 5, 20}), 5, 5};
  CHECK_EQ(removals_for(p, 2), 1);

  Move moves[kMaxMoves];
  int n = generate_moves(p, moves);
  for (int i = 0; i < n; ++i)
    if (moves[i].remove >= 0) CHECK_EQ(moves[i].remove, 20);

  Position all_in_mills{squares({0, 1}), squares({3, 4, 5}), 5, 5};
  CHECK_EQ(removals_for(all_in_mills, 2), 3);
}

static void sliding_into_mill() {
  Position p{squares({0, 9, 22}), squares({5, 13, 20}), 0, 0};
  Move moves[kMaxMoves];
  int n = generate_moves(p, moves);
  int closing = 0;
  for (int i = 0; i < n; ++i)
    if (moves[i].from == 22 && moves[i].to == 21) {
      CHECK(moves[i].remove >= 0);
      ++closing;
    }
  CHECK_EQ(closing, 3);

  // the piece that leaves a line doesn't count for it anymore
  Position q{squares({0, 1, 4, 13}), squares({21, 22, 23}), 0, 0};
  n = generate_moves(q, moves);
  for (int i = 0; i < n; ++i)
    if (moves[i].from == 1) CHECK_EQ(moves[i].remove, -1);
}

static void flying() {
  Position p{squares({0, 12, 23}), squares({5, 7, 16, 19}), 0, 0};
  CHECK(p.flying());
  Move moves[kMaxMoves];
  int n = generate_moves(p, moves);
  int empty = popcount(p.empty());
  CHECK_EQ(n, 3 * empty);

  Position four{squares({0, 12, 23, 6}), squares({5, 7, 16, 19}), 0, 0};
  CHECK(!four.flying());
}

static void losing() {
  Position blocked{squares({0, 2, 21, 23}), squares({1, 9, 14, 22}), 0, 0};
  Move moves[kMaxMoves];
  CHECK_EQ(generate_moves(blocked, moves), 0);
  CHECK(is_lost(blocked));

  Position two{squares({0, 12}), squares({5, 7, 16}), 0, 0};
  CHECK(is_lost(two));

  Position two_with_hand{squares({0, 12}), squares({5, 7, 16}), 1, 0};
  CHECK(!is_lost(two_with_hand));

  Position three_flying{squares({0, 12, 23}), squares({1, 9, 14, 22}), 0, 0};
  CHECK(!is_lost(three_flying));
}

int main() {
  start_position();
  apply_swaps_sides();
  removal_rules();
  sliding_into_mill();
  flying();
  losing();
  return finish();
}
