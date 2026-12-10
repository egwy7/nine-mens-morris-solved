#pragma once

#include <morris/symmetry.hpp>

#include <array>
#include <bit>
#include <cstdint>
#include <mutex>
#include <vector>

namespace morris {

namespace detail {

constexpr std::array<std::array<std::uint64_t, kPoints + 1>, kPoints + 1> make_binom() {
  std::array<std::array<std::uint64_t, kPoints + 1>, kPoints + 1> c{};
  for (int n = 0; n <= kPoints; ++n) {
    c[n][0] = 1;
    for (int k = 1; k <= n; ++k) c[n][k] = c[n - 1][k - 1] + (k < n ? c[n - 1][k] : 0);
  }
  return c;
}

inline constexpr auto kBinom = make_binom();

}  // namespace detail

constexpr std::uint64_t binom(int n, int k) {
  return (k < 0 || n < 0 || k > n) ? 0 : detail::kBinom[n][k];
}

// colex rank: sum of C(c_i, i) over the set bits c_1 < c_2 < ... (i from 1)
constexpr std::uint64_t colex_rank(Bits set) {
  std::uint64_t r = 0;
  int i = 1;
  for (Bits b = set; b; b &= b - 1, ++i) r += binom(std::countr_zero(b), i);
  return r;
}

constexpr Bits colex_unrank(std::uint64_t r, int k, int n) {
  Bits set = 0;
  int c = n - 1;
  for (int i = k; i >= 1; --i) {
    while (binom(c, i) > r) --c;
    set |= bit(c);
    r -= binom(c, i);
    --c;
  }
  return set;
}

// packs the bits of x that lie inside mask into the low bits
constexpr Bits compress(Bits x, Bits mask) {
  Bits out = 0;
  int j = 0;
  for (Bits m = mask; m; m &= m - 1, ++j)
    if (x & (m & (~m + 1))) out |= bit(j);
  return out;
}

constexpr Bits deposit(Bits x, Bits mask) {
  Bits out = 0;
  int j = 0;
  for (Bits m = mask; m; m &= m - 1, ++j)
    if (x >> j & 1) out |= m & (~m + 1);
  return out;
}

// one entry per symmetry class of k-piece sets, represented by its smallest member
class SetOrbits {
 public:
  explicit SetOrbits(int k) : id_by_rank_(binom(kPoints, k), -1) {
    if (k == 0) {
      add(0);
      return;
    }
    for (Bits s = (Bits{1} << k) - 1; s <= kFull;) {
      if (canonical_set(s) == s) add(s);
      Bits low = s & (~s + 1);
      Bits ripple = s + low;
      s = (((ripple ^ s) >> 2) / low) | ripple;
    }
  }

  int count() const { return static_cast<int>(reps_.size()); }
  Bits rep(int id) const { return reps_[id]; }
  int id_of(Bits canonical) const { return id_by_rank_[colex_rank(canonical)]; }

  const std::vector<Bits>& reps() const { return reps_; }
  const std::vector<std::int32_t>& ids_by_rank() const { return id_by_rank_; }

 private:
  void add(Bits s) {
    id_by_rank_[colex_rank(s)] = count();
    reps_.push_back(s);
  }

  std::vector<Bits> reps_;
  std::vector<std::int32_t> id_by_rank_;
};

inline const SetOrbits& set_orbits(int k) {
  static std::once_flag flags[kPoints + 1];
  static const SetOrbits* tables[kPoints + 1] = {};
  std::call_once(flags[k], [k] { tables[k] = new SetOrbits(k); });
  return *tables[k];
}

// all positions with nu pieces for the side to move and nt for the other side.
// slot = (symmetry class of us) * C(24 - nu, nt) + rank of them among the free squares.
// when us has a nontrivial stabilizer a few slots hold symmetric copies; lookups
// always go to the canonical one.
class Subspace {
 public:
  Subspace(int nu, int nt)
      : nu_(nu), nt_(nt), orbits_(&set_orbits(nu)), them_count_(binom(kPoints - nu, nt)) {}

  int nu() const { return nu_; }
  int nt() const { return nt_; }
  std::uint64_t size() const { return orbits_->count() * them_count_; }

  std::uint64_t index_of(Bits us, Bits them) const {
    Canonical c = canonicalize(us, them);
    return index_of_canonical(c.us, c.them);
  }

  std::uint64_t index_of_canonical(Bits us, Bits them) const {
    return static_cast<std::uint64_t>(orbits_->id_of(us)) * them_count_ +
           colex_rank(compress(them, kFull & ~us));
  }

  void position_at(std::uint64_t i, Bits& us, Bits& them) const {
    us = orbits_->rep(static_cast<int>(i / them_count_));
    them = deposit(colex_unrank(i % them_count_, nt_, kPoints - nu_), kFull & ~us);
  }

 private:
  int nu_;
  int nt_;
  const SetOrbits* orbits_;
  std::uint64_t them_count_;
};

}  // namespace morris
