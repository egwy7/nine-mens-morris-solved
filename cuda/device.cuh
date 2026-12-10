#pragma once

// Device side copies of the board, symmetry and index code. The host versions
// in core/ are the reference; gpusolve is checked against them byte for byte.

#include <morris/value.hpp>

#include <cstdint>

namespace morris::gpu {

using Bits = std::uint32_t;
using u64 = std::uint64_t;

constexpr Bits kFull = (Bits{1} << 24) - 1;
constexpr int kMaxPieces = 9;

__device__ Bits d_adjacent[24];
__device__ Bits d_mill_partners[24][2];
__device__ Bits d_mill_mask[16];
__device__ Bits d_sym[16][3][256];
__device__ u64 d_binom[25][25];

__constant__ const std::int32_t* d_orbit_id[kMaxPieces + 1];
__constant__ const Bits* d_orbit_rep[kMaxPieces + 1];
__constant__ Value* d_table[kMaxPieces + 1][kMaxPieces + 1];

__device__ __forceinline__ Bits bit(int sq) { return Bits{1} << sq; }
__device__ __forceinline__ int ctz(Bits b) { return __ffs(b) - 1; }
__device__ __forceinline__ int pop(Bits b) { return __popc(b); }
__device__ __forceinline__ Bits lowest(Bits b) { return b & (~b + 1); }

__device__ __forceinline__ bool closes_mill(Bits own, int sq) {
  const Bits a = d_mill_partners[sq][0], b = d_mill_partners[sq][1];
  return (own & a) == a || (own & b) == b;
}

__device__ __forceinline__ Bits pieces_in_mills(Bits own) {
  Bits r = 0;
#pragma unroll
  for (int i = 0; i < 16; ++i)
    if ((own & d_mill_mask[i]) == d_mill_mask[i]) r |= d_mill_mask[i];
  return r;
}

__device__ __forceinline__ Bits transform(Bits b, int s) {
  return d_sym[s][0][b & 0xff] | d_sym[s][1][(b >> 8) & 0xff] | d_sym[s][2][(b >> 16) & 0xff];
}

__device__ __forceinline__ void canonicalize(Bits& us, Bits& them) {
  Bits best_us = us, best_them = them;
  for (int s = 1; s < 16; ++s) {
    const Bits u = transform(us, s);
    if (u > best_us) continue;
    const Bits t = transform(them, s);
    if (u < best_us || t < best_them) {
      best_us = u;
      best_them = t;
    }
  }
  us = best_us;
  them = best_them;
}

__device__ __forceinline__ u64 colex_rank(Bits set) {
  u64 r = 0;
  for (int i = 1; set; set &= set - 1, ++i) r += d_binom[ctz(set)][i];
  return r;
}

__device__ __forceinline__ Bits colex_unrank(u64 r, int k, int n) {
  Bits set = 0;
  int c = n - 1;
  for (int i = k; i >= 1; --i) {
    while (d_binom[c][i] > r) --c;
    set |= bit(c);
    r -= d_binom[c][i];
    --c;
  }
  return set;
}

__device__ __forceinline__ Bits compress(Bits x, Bits mask) {
  Bits out = 0;
  for (int j = 0; mask; mask &= mask - 1, ++j)
    if (x & lowest(mask)) out |= bit(j);
  return out;
}

__device__ __forceinline__ Bits deposit(Bits x, Bits mask) {
  Bits out = 0;
  for (int j = 0; mask; mask &= mask - 1, ++j)
    if (x >> j & 1) out |= lowest(mask);
  return out;
}

// us_hand only matters for the "fewer than 3 pieces left" check; the right
// tables for the hands in question have to be in d_table
__device__ __forceinline__ Value lookup(Bits us, Bits them, int us_hand) {
  const int nu = pop(us);
  if (nu + us_hand < 3) return from_plies(0);
  const int nt = pop(them);
  canonicalize(us, them);
  const u64 id = static_cast<u64>(d_orbit_id[nu][colex_rank(us)]);
  const u64 idx = id * d_binom[24 - nu][nt] + colex_rank(compress(them, kFull & ~us));
  return d_table[nu][nt][idx];
}

__device__ __forceinline__ void position_at(u64 i, int nu, int nt, Bits& us, Bits& them) {
  const u64 count = d_binom[24 - nu][nt];
  us = d_orbit_rep[nu][i / count];
  them = deposit(colex_unrank(i % count, nt, 24 - nu), kFull & ~us);
}

// calls visit(child_us, child_them) for every legal move, children seen from the
// opponent's side; stops early when visit returns true. returns false if there is no move.
template <class Visit>
__device__ __forceinline__ bool for_each_child(Bits us, Bits them, Visit&& visit) {
  const Bits empty = kFull & ~(us | them);
  const bool fly = pop(us) == 3;
  Bits removable = 0;
  bool removable_ready = false;
  bool any = false;

  for (Bits f = us; f; f &= f - 1) {
    const int from = ctz(f);
    const Bits targets = fly ? empty : (d_adjacent[from] & empty);
    const Bits base = us & ~bit(from);
    for (Bits t = targets; t; t &= t - 1) {
      const int to = ctz(t);
      const Bits moved = base | bit(to);
      any = true;
      if (closes_mill(moved, to)) {
        if (!removable_ready) {
          removable = them & ~pieces_in_mills(them);
          if (!removable) removable = them;
          removable_ready = true;
        }
        if (removable) {
          for (Bits r = removable; r; r &= r - 1)
            if (visit(them & ~lowest(r), moved)) return true;
          continue;
        }
      }
      if (visit(them, moved)) return true;
    }
  }
  return any;
}

// same for the placement phase: one piece from hand onto any empty square
template <class Visit>
__device__ __forceinline__ bool for_each_placement(Bits us, Bits them, Visit&& visit) {
  const Bits empty = kFull & ~(us | them);
  Bits removable = 0;
  bool removable_ready = false;

  for (Bits t = empty; t; t &= t - 1) {
    const int to = ctz(t);
    const Bits placed = us | bit(to);
    if (closes_mill(placed, to)) {
      if (!removable_ready) {
        removable = them & ~pieces_in_mills(them);
        if (!removable) removable = them;
        removable_ready = true;
      }
      if (removable) {
        for (Bits r = removable; r; r &= r - 1)
          if (visit(them & ~lowest(r), placed)) return true;
        continue;
      }
    }
    if (visit(them, placed)) return true;
  }
  return empty != 0;
}

struct Best {
  int fastest_win = -1;
  int slowest_loss = -1;
  bool any_draw = false;

  __device__ __forceinline__ void add(Value cv) {
    if (cv == kDraw) {
      any_draw = true;
    } else if (is_loss(cv)) {
      const int p = plies(cv) + 1;
      if (fastest_win < 0 || p < fastest_win) fastest_win = p;
    } else {
      const int p = plies(cv) + 1;
      if (p > slowest_loss) slowest_loss = p;
    }
  }

  __device__ __forceinline__ Value value(bool any_move) const {
    if (!any_move) return from_plies(0);
    if (fastest_win >= 0) return from_plies(fastest_win);
    if (any_draw) return kDraw;
    return from_plies(slowest_loss);
  }
};

// moving phase, sweep k: the value this still undecided slot gets now, or kDraw
__device__ __forceinline__ Value moving_step(Bits us, Bits them, int k) {
  if (k == 0)
    return for_each_child(us, them, [](Bits, Bits) { return true; }) ? kDraw : from_plies(0);
  bool all_children_win = true, win = false;
  const bool any = for_each_child(us, them, [&](Bits cu, Bits ct) {
    const Value cv = lookup(cu, ct, 0);
    if (cv == kDraw || plies(cv) > k - 1) {
      all_children_win = false;
      return false;
    }
    if (is_loss(cv)) {
      win = true;
      return true;
    }
    return false;
  });
  return any && (win || all_children_win) ? from_plies(k) : kDraw;
}

// what a moving phase slot must hold given its children
__device__ __forceinline__ Value moving_value(Bits us, Bits them) {
  Best best;
  const bool any = for_each_child(us, them, [&](Bits cu, Bits ct) {
    best.add(lookup(cu, ct, 0));
    return false;
  });
  return best.value(any);
}

// placement phase: the child has the other side to move, holding ht in hand
__device__ __forceinline__ Value placing_value(Bits us, Bits them, int ht) {
  Best best;
  const bool any = for_each_placement(us, them, [&](Bits cu, Bits ct) {
    best.add(lookup(cu, ct, ht));
    return false;
  });
  return best.value(any);
}

}  // namespace morris::gpu
