// Cross-checks the bitboard move generator against a slow, straightforward
// one written directly from the rules with its own board tables.

#include <morris/position.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <random>
#include <tuple>
#include <vector>

#include "check.hpp"

using namespace morris;

namespace naive {

const std::vector<std::vector<int>> neighbors = {
    {1, 9},         {0, 2, 4},       {1, 14},     {4, 10},      {1, 3, 5, 7},
    {4, 13},        {7, 11},         {4, 6, 8},   {7, 12},      {0, 10, 21},
    {3, 9, 11, 18}, {6, 10, 15},     {8, 13, 17}, {5, 12, 14, 20},
    {2, 13, 23},    {11, 16},        {15, 17, 19}, {12, 16},    {10, 19},
    {16, 18, 20, 22}, {13, 19},      {9, 22},     {19, 21, 23}, {14, 22},
};

const int mills[16][3] = {
    {0, 1, 2},   {0, 9, 21},   {1, 4, 7},    {2, 14, 23},
    {3, 4, 5},   {3, 10, 18},  {5, 13, 20},  {6, 7, 8},
    {6, 11, 15}, {8, 12, 17},  {9, 10, 11},  {12, 13, 14},
    {15, 16, 17}, {16, 19, 22}, {18, 19, 20}, {21, 22, 23},
};

struct Board {
  std::array<int, 24> cell{};  // 0 empty, 1 side to move, 2 opponent
  int hand[3]{};
};

bool in_mill(const Board& b, int who, int sq) {
  for (const auto& m : mills) {
    bool contains = m[0] == sq || m[1] == sq || m[2] == sq;
    if (contains && b.cell[m[0]] == who && b.cell[m[1]] == who && b.cell[m[2]] == who)
      return true;
  }
  return false;
}

Position to_position(const Board& b) {
  Position p;
  p.us = p.them = 0;
  for (int sq = 0; sq < 24; ++sq) {
    if (b.cell[sq] == 2) p.us |= Bits{1} << sq;
    if (b.cell[sq] == 1) p.them |= Bits{1} << sq;
  }
  p.us_hand = static_cast<std::uint8_t>(b.hand[2]);
  p.them_hand = static_cast<std::uint8_t>(b.hand[1]);
  return p;
}

std::vector<Position> children(const Position& p) {
  Board b;
  for (int sq = 0; sq < 24; ++sq) {
    if ((p.us >> sq) & 1) b.cell[sq] = 1;
    if ((p.them >> sq) & 1) b.cell[sq] = 2;
  }
  b.hand[1] = p.us_hand;
  b.hand[2] = p.them_hand;

  std::vector<Position> out;
  int on_board = 0;
  for (int c : b.cell) on_board += c == 1;
  if (on_board + b.hand[1] < 3) return out;

  auto after_move = [&](int to) {
    if (!in_mill(b, 1, to)) {
      out.push_back(to_position(b));
      return;
    }
    std::vector<int> all, outside;
    for (int sq = 0; sq < 24; ++sq) {
      if (b.cell[sq] != 2) continue;
      all.push_back(sq);
      if (!in_mill(b, 2, sq)) outside.push_back(sq);
    }
    const auto& targets = outside.empty() ? all : outside;
    if (targets.empty()) {
      out.push_back(to_position(b));
      return;
    }
    for (int r : targets) {
      b.cell[r] = 0;
      out.push_back(to_position(b));
      b.cell[r] = 2;
    }
  };

  if (b.hand[1] > 0) {
    for (int to = 0; to < 24; ++to) {
      if (b.cell[to] != 0) continue;
      b.cell[to] = 1;
      --b.hand[1];
      after_move(to);
      ++b.hand[1];
      b.cell[to] = 0;
    }
    return out;
  }

  bool fly = on_board == 3;
  for (int from = 0; from < 24; ++from) {
    if (b.cell[from] != 1) continue;
    std::vector<int> targets;
    if (fly) {
      for (int sq = 0; sq < 24; ++sq)
        if (b.cell[sq] == 0) targets.push_back(sq);
    } else {
      for (int sq : neighbors[from])
        if (b.cell[sq] == 0) targets.push_back(sq);
    }
    for (int to : targets) {
      b.cell[from] = 0;
      b.cell[to] = 1;
      after_move(to);
      b.cell[to] = 0;
      b.cell[from] = 1;
    }
  }
  return out;
}

}  // namespace naive

static auto key(const Position& p) {
  return std::make_tuple(p.us, p.them, p.us_hand, p.them_hand);
}

static std::vector<Position> fast_children(const Position& p) {
  std::vector<Position> out;
  if (is_lost(p)) return out;
  Move moves[kMaxMoves];
  int n = generate_moves(p, moves);
  for (int i = 0; i < n; ++i) out.push_back(apply_move(p, moves[i]));
  return out;
}

static bool same_children(const Position& p) {
  auto a = fast_children(p);
  auto b = naive::children(p);
  auto less = [](const Position& x, const Position& y) { return key(x) < key(y); };
  std::sort(a.begin(), a.end(), less);
  std::sort(b.begin(), b.end(), less);
  return a == b;
}

static std::uint64_t perft_naive(const Position& p, int depth) {
  if (depth == 0) return 1;
  auto kids = naive::children(p);
  if (depth == 1) return kids.size();
  std::uint64_t total = 0;
  for (const auto& c : kids) total += perft_naive(c, depth - 1);
  return total;
}

static std::uint64_t perft_fast(const Position& p, int depth) {
  if (depth == 0) return 1;
  auto kids = fast_children(p);
  if (depth == 1) return kids.size();
  std::uint64_t total = 0;
  for (const auto& c : kids) total += perft_fast(c, depth - 1);
  return total;
}

static void random_games() {
  std::mt19937 rng(12345);
  int positions = 0, mismatches = 0;
  for (int game = 0; game < 3000; ++game) {
    Position p;
    for (int ply = 0; ply < 300; ++ply) {
      ++positions;
      if (!same_children(p)) {
        if (++mismatches <= 5)
          std::fprintf(stderr, "mismatch: us=%06x them=%06x hands=%d/%d\n",
                       (unsigned)p.us, (unsigned)p.them, p.us_hand, p.them_hand);
      }
      auto kids = fast_children(p);
      if (kids.empty()) break;
      p = kids[std::uniform_int_distribution<size_t>(0, kids.size() - 1)(rng)];
    }
  }
  std::printf("compared %d positions\n", positions);
  CHECK_EQ(mismatches, 0);
}

static void random_boards() {
  // positions a random game rarely reaches: few pieces, flying, blocked
  std::mt19937 rng(777);
  int mismatches = 0;
  for (int i = 0; i < 200000; ++i) {
    std::array<int, 24> order;
    for (int k = 0; k < 24; ++k) order[k] = k;
    std::shuffle(order.begin(), order.end(), rng);
    int nu = std::uniform_int_distribution<int>(2, 9)(rng);
    int nt = std::uniform_int_distribution<int>(2, 9)(rng);
    Position p{0, 0, 0, 0};
    for (int k = 0; k < nu; ++k) p.us |= bit(order[k]);
    for (int k = nu; k < nu + nt; ++k) p.them |= bit(order[k]);
    if (rng() % 4 == 0) {
      p.us_hand = static_cast<std::uint8_t>(rng() % 3);
      p.them_hand = p.us_hand;
    }
    if (!same_children(p)) ++mismatches;
  }
  CHECK_EQ(mismatches, 0);
}

static void perft_matches() {
  Position start;
  for (int d = 1; d <= 5; ++d) CHECK_EQ(perft_fast(start, d), perft_naive(start, d));
}

int main() {
  random_games();
  random_boards();
  perft_matches();
  return finish();
}
