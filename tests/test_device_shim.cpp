// Compiles cuda/device.cuh as plain C++ and checks it against the host code,
// so the GPU side can be tested without a GPU.

#include <bit>
#include <cstring>

#define __device__
#define __constant__
#define __forceinline__ inline
static inline int __ffs(unsigned x) { return x ? std::countr_zero(x) + 1 : 0; }
static inline int __popc(unsigned x) { return std::popcount(x); }

#ifdef _MSC_VER
#pragma warning(disable : 4068)
#endif

#include "../cuda/device.cuh"

#include <morris/tablebase.hpp>

#include <algorithm>
#include <random>
#include <utility>
#include <vector>

#include "check.hpp"

namespace g = morris::gpu;
using namespace morris;

static void upload(const MovingTablebase& tb) {
  std::memcpy(g::d_adjacent, kAdjacent.data(), sizeof g::d_adjacent);
  std::memcpy(g::d_mill_partners, kMillPartners.data(), sizeof g::d_mill_partners);
  std::memcpy(g::d_mill_mask, kMillMask.data(), sizeof g::d_mill_mask);
  std::memcpy(g::d_sym, &kSymTable, sizeof g::d_sym);
  std::memcpy(g::d_binom, &detail::kBinom, sizeof g::d_binom);
  for (int k = 3; k <= 9; ++k) {
    g::d_orbit_id[k] = set_orbits(k).ids_by_rank().data();
    g::d_orbit_rep[k] = set_orbits(k).reps().data();
  }
  for (int nu = 3; nu <= 9; ++nu)
    for (int nt = 3; nt <= 9; ++nt)
      g::d_table[nu][nt] =
          tb.has(nu, nt) ? const_cast<Value*>(tb.table(nu, nt).v.data()) : nullptr;
}

static void children_match(Bits us, Bits them) {
  std::vector<std::pair<Bits, Bits>> host, dev;
  const Position p{us, them, 0, 0};
  Move moves[kMaxMoves];
  const int n = generate_moves(p, moves);
  for (int i = 0; i < n; ++i) {
    Position c = apply_move(p, moves[i]);
    host.emplace_back(c.us, c.them);
  }
  const bool any = g::for_each_child(us, them, [&](g::Bits cu, g::Bits ct) {
    dev.emplace_back(cu, ct);
    return false;
  });
  CHECK_EQ(any, n > 0);
  std::sort(host.begin(), host.end());
  std::sort(dev.begin(), dev.end());
  CHECK(host == dev);
}

int main() {
  MovingTablebase tb;
  tb.solve_up_to(7);
  upload(tb);

  std::mt19937 rng(42);
  for (auto [nu, nt] : {std::pair{3, 3}, std::pair{3, 4}, std::pair{4, 3}}) {
    const auto& t = tb.table(nu, nt);
    for (int i = 0; i < 50000; ++i) {
      const std::uint64_t idx = rng() % t.v.size();
      Bits hu, ht;
      t.sub.position_at(idx, hu, ht);
      g::Bits du, dt;
      g::position_at(idx, nu, nt, du, dt);
      CHECK(hu == du && ht == dt);
      CHECK_EQ(g::lookup(hu, ht), tb.lookup(hu, ht));
      children_match(hu, ht);
    }
  }

  // random boards with up to 9 pieces a side, including the ones that block or fly
  for (int i = 0; i < 100000; ++i) {
    std::vector<int> order(kPoints);
    for (int k = 0; k < kPoints; ++k) order[k] = k;
    std::shuffle(order.begin(), order.end(), rng);
    const int nu = 3 + rng() % 7, nt = 3 + rng() % 7;
    Bits us = 0, them = 0;
    for (int k = 0; k < nu; ++k) us |= bit(order[k]);
    for (int k = nu; k < nu + nt; ++k) them |= bit(order[k]);
    children_match(us, them);

    Bits cu = us, ct = them;
    g::canonicalize(cu, ct);
    Canonical c = canonicalize(us, them);
    CHECK(cu == c.us && ct == c.them);
  }
  return finish();
}
