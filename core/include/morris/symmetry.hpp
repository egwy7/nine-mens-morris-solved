#pragma once

#include <morris/board.hpp>

#include <array>

namespace morris {

inline constexpr int kSymmetries = 16;

namespace detail {

// ring 0 is the outer square; each ring is listed clockwise from its top-left corner
inline constexpr int kRingSquare[3][8] = {
    {0, 1, 2, 14, 23, 22, 21, 9},
    {3, 4, 5, 13, 20, 19, 18, 10},
    {6, 7, 8, 12, 17, 16, 15, 11},
};

using Perm = std::array<int, kPoints>;

// bits 0-1: quarter turns, bit 2: mirror, bit 3: swap inner and outer ring
constexpr std::array<Perm, kSymmetries> make_perms() {
  std::array<Perm, kSymmetries> perms{};
  for (int s = 0; s < kSymmetries; ++s) {
    const int turns = s & 3;
    const bool mirror = s & 4;
    const bool swap = s & 8;
    for (int r = 0; r < 3; ++r) {
      for (int k = 0; k < 8; ++k) {
        int kk = mirror ? (10 - k) % 8 : k;
        kk = (kk + 2 * turns) % 8;
        int rr = swap ? 2 - r : r;
        perms[s][kRingSquare[r][k]] = kRingSquare[rr][kk];
      }
    }
  }
  return perms;
}

using ByteTables = std::array<std::array<std::array<Bits, 256>, 3>, kSymmetries>;

constexpr ByteTables make_byte_tables(const std::array<Perm, kSymmetries>& perms) {
  ByteTables t{};
  for (int s = 0; s < kSymmetries; ++s)
    for (int chunk = 0; chunk < 3; ++chunk)
      for (int v = 0; v < 256; ++v) {
        Bits out = 0;
        for (int b = 0; b < 8; ++b)
          if (v >> b & 1) out |= bit(perms[s][chunk * 8 + b]);
        t[s][chunk][v] = out;
      }
  return t;
}

}  // namespace detail

inline constexpr std::array<detail::Perm, kSymmetries> kSymPerm = detail::make_perms();
inline constexpr detail::ByteTables kSymTable = detail::make_byte_tables(kSymPerm);

constexpr Bits transform(Bits b, int sym) {
  return kSymTable[sym][0][b & 0xff] | kSymTable[sym][1][(b >> 8) & 0xff] |
         kSymTable[sym][2][(b >> 16) & 0xff];
}

struct Canonical {
  Bits us;
  Bits them;
  int sym;
};

// smallest (us, them) pair over all symmetries, us compared first
constexpr Canonical canonicalize(Bits us, Bits them) {
  Canonical best{us, them, 0};
  for (int s = 1; s < kSymmetries; ++s) {
    Bits u = transform(us, s);
    if (u > best.us) continue;
    Bits t = transform(them, s);
    if (u < best.us || t < best.them) best = Canonical{u, t, s};
  }
  return best;
}

constexpr Bits canonical_set(Bits b) {
  Bits best = b;
  for (int s = 1; s < kSymmetries; ++s) {
    Bits t = transform(b, s);
    if (t < best) best = t;
  }
  return best;
}

}  // namespace morris
