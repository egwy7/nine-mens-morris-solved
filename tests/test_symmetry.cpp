#include <morris/position.hpp>
#include <morris/symmetry.hpp>

#include <algorithm>
#include <random>
#include <set>
#include <tuple>
#include <vector>

#include "check.hpp"

using namespace morris;

static Bits slow_transform(Bits b, int s) {
  Bits out = 0;
  for (int sq = 0; sq < kPoints; ++sq)
    if (b >> sq & 1) out |= bit(kSymPerm[s][sq]);
  return out;
}

static void perms_are_board_symmetries() {
  std::set<std::vector<int>> distinct;
  for (int s = 0; s < kSymmetries; ++s) {
    const auto& p = kSymPerm[s];
    distinct.insert(std::vector<int>(p.begin(), p.end()));

    Bits image = 0;
    for (int sq = 0; sq < kPoints; ++sq) image |= bit(p[sq]);
    CHECK_EQ(image, kFull);

    for (int a = 0; a < kPoints; ++a)
      CHECK_EQ(slow_transform(kAdjacent[a], s), kAdjacent[p[a]]);

    std::set<Bits> mills(kMillMask.begin(), kMillMask.end());
    for (Bits m : kMillMask) CHECK(mills.count(slow_transform(m, s)) == 1);
  }
  CHECK_EQ(distinct.size(), size_t{16});

  for (int sq = 0; sq < kPoints; ++sq) CHECK_EQ(kSymPerm[0][sq], sq);

  for (int a = 0; a < kSymmetries; ++a)
    for (int b = 0; b < kSymmetries; ++b) {
      std::vector<int> composed(kPoints);
      for (int sq = 0; sq < kPoints; ++sq) composed[sq] = kSymPerm[a][kSymPerm[b][sq]];
      CHECK(distinct.count(composed) == 1);
    }
}

static void fast_transform_matches() {
  std::mt19937 rng(1);
  for (int i = 0; i < 20000; ++i) {
    Bits b = rng() & kFull;
    for (int s = 0; s < kSymmetries; ++s) CHECK_EQ(transform(b, s), slow_transform(b, s));
  }
}

static void canonical_is_orbit_minimum() {
  std::mt19937 rng(2);
  for (int i = 0; i < 20000; ++i) {
    Bits us = rng() & kFull;
    Bits them = rng() & kFull & ~us;
    Canonical c = canonicalize(us, them);
    CHECK_EQ(transform(us, c.sym), c.us);
    CHECK_EQ(transform(them, c.sym), c.them);
    for (int s = 0; s < kSymmetries; ++s) {
      Bits u = transform(us, s), t = transform(them, s);
      CHECK(std::make_pair(c.us, c.them) <= std::make_pair(u, t));
      Canonical d = canonicalize(u, t);
      CHECK(d.us == c.us && d.them == c.them);
    }
  }
}

static std::vector<std::tuple<Bits, Bits, int, int>> children_keys(const Position& p) {
  std::vector<std::tuple<Bits, Bits, int, int>> out;
  if (is_lost(p)) return out;
  Move moves[kMaxMoves];
  int n = generate_moves(p, moves);
  for (int i = 0; i < n; ++i) {
    Position c = apply_move(p, moves[i]);
    out.emplace_back(c.us, c.them, c.us_hand, c.them_hand);
  }
  std::sort(out.begin(), out.end());
  return out;
}

static void rules_respect_symmetry() {
  std::mt19937 rng(3);
  for (int i = 0; i < 20000; ++i) {
    std::vector<int> order(kPoints);
    for (int k = 0; k < kPoints; ++k) order[k] = k;
    std::shuffle(order.begin(), order.end(), rng);
    int nu = 2 + rng() % 8, nt = 2 + rng() % 8;
    Position p{0, 0, 0, 0};
    for (int k = 0; k < nu; ++k) p.us |= bit(order[k]);
    for (int k = nu; k < nu + nt; ++k) p.them |= bit(order[k]);
    if (rng() % 3 == 0) p.us_hand = p.them_hand = static_cast<std::uint8_t>(1 + rng() % 3);

    auto base = children_keys(p);
    for (int s = 1; s < kSymmetries; ++s) {
      Position q{transform(p.us, s), transform(p.them, s), p.us_hand, p.them_hand};
      auto mapped = base;
      for (auto& child : mapped) {
        std::get<0>(child) = transform(std::get<0>(child), s);
        std::get<1>(child) = transform(std::get<1>(child), s);
      }
      std::sort(mapped.begin(), mapped.end());
      CHECK(children_keys(q) == mapped);
    }
  }
}

int main() {
  perms_are_board_symmetries();
  fast_transform_matches();
  canonical_is_orbit_minimum();
  rules_respect_symmetry();
  return finish();
}
