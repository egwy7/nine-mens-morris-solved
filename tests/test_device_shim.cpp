// Compiles cuda/device.cuh as plain C++ and checks it against the host code,
// so the GPU side can be tested without a GPU. The kernels are replayed here
// one thread at a time, writing in place the way the GPU does.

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

static void upload_static() {
  std::memcpy(g::d_adjacent, kAdjacent.data(), sizeof g::d_adjacent);
  std::memcpy(g::d_mill_partners, kMillPartners.data(), sizeof g::d_mill_partners);
  std::memcpy(g::d_mill_mask, kMillMask.data(), sizeof g::d_mill_mask);
  std::memcpy(g::d_sym, &kSymTable, sizeof g::d_sym);
  std::memcpy(g::d_binom, &detail::kBinom, sizeof g::d_binom);
  for (int k = 0; k <= 9; ++k) {
    g::d_orbit_id[k] = set_orbits(k).ids_by_rank().data();
    g::d_orbit_rep[k] = set_orbits(k).reps().data();
  }
}

static void clear_tables() {
  for (auto& row : g::d_table)
    for (auto& p : row) p = nullptr;
}

static void use_moving(const MovingTablebase& tb) {
  clear_tables();
  for (int nu = 3; nu <= 9; ++nu)
    for (int nt = 3; nt <= 9; ++nt)
      if (tb.has(nu, nt)) g::d_table[nu][nt] = const_cast<Value*>(tb.table(nu, nt).v.data());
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

static void placements_match(Bits us, Bits them) {
  std::vector<std::pair<Bits, Bits>> host, dev;
  const Position p{us, them, 2, 2};
  Move moves[kMaxMoves];
  const int n = generate_moves(p, moves);
  for (int i = 0; i < n; ++i) {
    Position c = apply_move(p, moves[i]);
    host.emplace_back(c.us, c.them);
  }
  const bool any = g::for_each_placement(us, them, [&](g::Bits cu, g::Bits ct) {
    dev.emplace_back(cu, ct);
    return false;
  });
  CHECK_EQ(any, n > 0);
  std::sort(host.begin(), host.end());
  std::sort(dev.begin(), dev.end());
  CHECK(host == dev);
}

static void building_blocks(const MovingTablebase& tb, std::mt19937& rng) {
  use_moving(tb);
  for (auto [nu, nt] : {std::pair{3, 3}, std::pair{3, 4}, std::pair{4, 3}, std::pair{4, 4}}) {
    const auto& t = tb.table(nu, nt);
    for (int i = 0; i < 20000; ++i) {
      const std::uint64_t idx = rng() % t.v.size();
      Bits hu, ht;
      t.sub.position_at(idx, hu, ht);
      g::Bits du, dt;
      g::position_at(idx, nu, nt, du, dt);
      CHECK(hu == du && ht == dt);
      CHECK_EQ(g::lookup(hu, ht, 0), tb.lookup(hu, ht));
      CHECK_EQ(g::moving_value(hu, ht), t.v[idx]);
      children_match(hu, ht);
    }
  }

  for (int i = 0; i < 100000; ++i) {
    std::vector<int> order(kPoints);
    for (int k = 0; k < kPoints; ++k) order[k] = k;
    std::shuffle(order.begin(), order.end(), rng);
    const int nu = rng() % 10, nt = rng() % 10;
    Bits us = 0, them = 0;
    for (int k = 0; k < nu; ++k) us |= bit(order[k]);
    for (int k = nu; k < nu + nt; ++k) them |= bit(order[k]);
    placements_match(us, them);
    if (nu >= 3 && nt >= 3) children_match(us, them);

    Bits cu = us, ct = them;
    g::canonicalize(cu, ct);
    Canonical c = canonicalize(us, them);
    CHECK(cu == c.us && ct == c.them);
  }
}

// the same loop gpusolve runs for a pair, with sweep_kernel done serially
static void replay_moving_pair(const MovingTablebase& tb, int a, int b) {
  std::vector<std::pair<int, int>> own = {{a, b}};
  if (a != b) own.emplace_back(b, a);

  use_moving(tb);
  std::vector<std::vector<Value>> tables;
  for (auto [nu, nt] : own) tables.emplace_back(Subspace(nu, nt).size(), kDraw);
  for (size_t j = 0; j < own.size(); ++j) g::d_table[own[j].first][own[j].second] = tables[j].data();

  int exits_longest = 0;
  for (auto [nu, nt] : own)
    if (nt - 1 >= 3)
      for (Value v : tb.table(nt - 1, nu).v)
        if (v != kDraw) exits_longest = std::max(exits_longest, plies(v));

  for (int k = 0;; ++k) {
    std::uint64_t changed = 0;
    for (size_t j = 0; j < own.size(); ++j) {
      auto [nu, nt] = own[j];
      auto& v = tables[j];
      for (std::uint64_t i = 0; i < v.size(); ++i) {
        if (v[i] != kDraw) continue;
        g::Bits us, them;
        g::position_at(i, nu, nt, us, them);
        const Value next = g::moving_step(us, them, k);
        if (next != kDraw) {
          v[i] = next;
          ++changed;
        }
      }
    }
    if (changed == 0 && k > 0 && k > exits_longest) break;
  }

  for (size_t j = 0; j < own.size(); ++j)
    CHECK(tables[j] == tb.table(own[j].first, own[j].second).v);
}

// the same loop gpusolve runs for the placement phase, compared with the cpu solver
static void replay_placing(const MovingTablebase& moving, int pieces) {
  PlacingTablebase cpu(moving, pieces);
  cpu.solve();

  for (int s = 1; s <= 2 * pieces; ++s) {
    const PlacingLevel level = placing_level(s);
    const int hu = level.hu, ht = level.ht, chu = ht, cht = hu - 1;
    for (int nu = 0; nu <= pieces; ++nu) {
      for (int nt = 0; nt <= pieces; ++nt) {
        if (!placing_table_valid(pieces, hu, ht, nu, nt)) continue;
        clear_tables();
        for (int cu : {nt, nt - 1}) {
          const int ct = nu + 1;
          if (cu < 0 || cu + chu < 3) continue;
          const auto& child = chu == 0 && cht == 0 ? moving.table(cu, ct)
                                                   : cpu.table(chu, cht, cu, ct);
          g::d_table[cu][ct] = const_cast<Value*>(child.v.data());
        }
        const auto& expected = cpu.table(hu, ht, nu, nt);
        std::uint64_t bad = 0;
        for (std::uint64_t i = 0; i < expected.v.size(); ++i) {
          g::Bits us, them;
          g::position_at(i, nu, nt, us, them);
          if (g::placing_value(us, them, ht) != expected.v[i]) ++bad;
        }
        CHECK_EQ(bad, 0);
      }
    }
  }
}

int main() {
  upload_static();
  MovingTablebase tb;
  tb.solve_pair(3, 3);
  tb.solve_pair(3, 4);
  tb.solve_pair(4, 4);

  std::mt19937 rng(42);
  building_blocks(tb, rng);
  replay_moving_pair(tb, 3, 3);
  replay_placing(tb, 3);
  replay_placing(tb, 4);
  return finish();
}
