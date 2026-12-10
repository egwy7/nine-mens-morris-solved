#include <morris/index.hpp>

#include <cstdint>
#include <random>
#include <vector>

#include "check.hpp"

using namespace morris;

static void binomials() {
  CHECK_EQ(binom(24, 9), 1307504);
  CHECK_EQ(binom(15, 9), 5005);
  CHECK_EQ(binom(5, 0), 1);
  CHECK_EQ(binom(3, 5), 0);
}

static void colex_is_dense() {
  for (int n : {6, 10}) {
    for (int k = 0; k <= n; ++k) {
      std::uint64_t expected = 0;
      for (Bits s = 0; s < (Bits{1} << n); ++s) {
        if (popcount(s) != k) continue;
        CHECK_EQ(colex_rank(s), expected);
        CHECK_EQ(colex_unrank(expected, k, n), s);
        ++expected;
      }
      CHECK_EQ(expected, binom(n, k));
    }
  }
}

static void compress_roundtrip() {
  std::mt19937 rng(4);
  for (int i = 0; i < 100000; ++i) {
    Bits mask = rng() & kFull;
    Bits x = rng() & mask;
    Bits packed = compress(x, mask);
    CHECK_EQ(popcount(packed), popcount(x));
    CHECK(packed < (Bits{1} << popcount(mask)) || popcount(mask) == 32);
    CHECK_EQ(deposit(packed, mask), x);
  }
}

// number of symmetry classes via Burnside: average count of fixed colorings
static std::uint64_t burnside(int nu, int nt) {
  std::uint64_t total = 0;
  for (int s = 0; s < kSymmetries; ++s) {
    std::vector<int> cycles;
    std::vector<bool> seen(kPoints);
    for (int sq = 0; sq < kPoints; ++sq) {
      if (seen[sq]) continue;
      int len = 0;
      for (int x = sq; !seen[x]; x = kSymPerm[s][x]) seen[x] = true, ++len;
      cycles.push_back(len);
    }
    // ways[a][b]: colorings of the cycles so far with a us-squares and b them-squares
    std::vector<std::vector<std::uint64_t>> ways(nu + 1, std::vector<std::uint64_t>(nt + 1));
    ways[0][0] = 1;
    for (int len : cycles) {
      auto next = ways;
      for (int a = 0; a <= nu; ++a)
        for (int b = 0; b <= nt; ++b) {
          if (!ways[a][b]) continue;
          if (a + len <= nu) next[a + len][b] += ways[a][b];
          if (b + len <= nt) next[a][b + len] += ways[a][b];
        }
      ways = next;
    }
    total += ways[nu][nt];
  }
  return total / kSymmetries;
}

static void subspace_covers_every_class(int nu, int nt) {
  Subspace sub(nu, nt);
  std::uint64_t canonical_slots = 0;
  for (std::uint64_t i = 0; i < sub.size(); ++i) {
    Bits us, them;
    sub.position_at(i, us, them);
    if (popcount(us) != nu || popcount(them) != nt || (us & them)) {
      CHECK(false);
      return;
    }
    std::uint64_t j = sub.index_of(us, them);
    Canonical c = canonicalize(us, them);
    if (j == i) {
      CHECK(c.us == us && c.them == them);
      ++canonical_slots;
    } else {
      Bits u2, t2;
      sub.position_at(j, u2, t2);
      CHECK(u2 == c.us && t2 == c.them);
    }
  }
  CHECK_EQ(canonical_slots, burnside(nu, nt));
}

static void random_lookups() {
  std::mt19937 rng(5);
  for (int i = 0; i < 200000; ++i) {
    int nu = 3 + rng() % 7, nt = 3 + rng() % 7;
    Bits us = 0, them = 0;
    while (popcount(us) < nu) us |= bit(rng() % kPoints);
    while (popcount(them) < nt) them |= bit(rng() % kPoints) & ~us;
    Subspace sub(nu, nt);
    std::uint64_t idx = sub.index_of(us, them);
    CHECK(idx < sub.size());
    Bits u2, t2;
    sub.position_at(idx, u2, t2);
    Canonical a = canonicalize(us, them), b = canonicalize(u2, t2);
    CHECK(a.us == b.us && a.them == b.them);
  }
}

static void orbit_counts() {
  for (int k = 0; k <= 12; ++k) CHECK_EQ(static_cast<std::uint64_t>(set_orbits(k).count()), burnside(k, 0));
}

int main() {
  binomials();
  colex_is_dense();
  compress_roundtrip();
  orbit_counts();
  subspace_covers_every_class(3, 3);
  subspace_covers_every_class(4, 3);
  subspace_covers_every_class(3, 4);
  subspace_covers_every_class(5, 4);
  subspace_covers_every_class(12, 12);
  random_lookups();
  return finish();
}
