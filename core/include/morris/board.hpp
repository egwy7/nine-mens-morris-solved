#pragma once

#include <array>
#include <bit>
#include <cstdint>

namespace morris {

// 0-----------1-----------2
// |           |           |
// |   3-------4-------5   |
// |   |       |       |   |
// |   |   6---7---8   |   |
// |   |   |       |   |   |
// 9---10--11      12--13--14
// |   |   |       |   |   |
// |   |   15--16--17  |   |
// |   |       |       |   |
// |   18------19------20  |
// |           |           |
// 21----------22----------23

using Bits = std::uint32_t;

inline constexpr int kPoints = 24;
inline constexpr int kMills = 16;
inline constexpr Bits kFull = (Bits{1} << kPoints) - 1;

constexpr Bits bit(int sq) { return Bits{1} << sq; }
constexpr int popcount(Bits b) { return std::popcount(b); }

inline constexpr std::array<std::array<int, 3>, kMills> kMillLines = {{
    {0, 1, 2},    {3, 4, 5},    {6, 7, 8},    {9, 10, 11},
    {12, 13, 14}, {15, 16, 17}, {18, 19, 20}, {21, 22, 23},
    {0, 9, 21},   {3, 10, 18},  {6, 11, 15},  {1, 4, 7},
    {16, 19, 22}, {8, 12, 17},  {5, 13, 20},  {2, 14, 23},
}};

namespace detail {

constexpr std::array<Bits, kMills> make_mill_masks() {
  std::array<Bits, kMills> m{};
  for (int i = 0; i < kMills; ++i)
    for (int sq : kMillLines[i]) m[i] |= bit(sq);
  return m;
}

constexpr std::array<Bits, kPoints> make_adjacency() {
  std::array<Bits, kPoints> adj{};
  for (const auto& line : kMillLines) {
    adj[line[0]] |= bit(line[1]);
    adj[line[1]] |= bit(line[0]) | bit(line[2]);
    adj[line[2]] |= bit(line[1]);
  }
  return adj;
}

constexpr std::array<std::array<Bits, 2>, kPoints> make_mill_partners() {
  std::array<std::array<Bits, 2>, kPoints> p{};
  std::array<int, kPoints> count{};
  for (const auto& line : kMillLines) {
    Bits mask = bit(line[0]) | bit(line[1]) | bit(line[2]);
    for (int sq : line) p[sq][count[sq]++] = mask & ~bit(sq);
  }
  return p;
}

}  // namespace detail

inline constexpr std::array<Bits, kMills> kMillMask = detail::make_mill_masks();
inline constexpr std::array<Bits, kPoints> kAdjacent = detail::make_adjacency();

// the two other squares of each of the two mills a square belongs to
inline constexpr std::array<std::array<Bits, 2>, kPoints> kMillPartners =
    detail::make_mill_partners();

constexpr bool closes_mill(Bits own, int sq) {
  for (Bits partners : kMillPartners[sq])
    if ((own & partners) == partners) return true;
  return false;
}

constexpr Bits pieces_in_mills(Bits own) {
  Bits r = 0;
  for (Bits m : kMillMask)
    if ((own & m) == m) r |= m;
  return r;
}

}  // namespace morris
