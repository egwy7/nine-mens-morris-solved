#pragma once

#include <morris/board.hpp>

#include <bit>
#include <cstdint>

namespace morris {

inline constexpr int kPiecesPerSide = 9;

// always seen from the side to move
struct Position {
  Bits us = 0;
  Bits them = 0;
  std::uint8_t us_hand = kPiecesPerSide;
  std::uint8_t them_hand = kPiecesPerSide;

  constexpr Bits empty() const { return kFull & ~(us | them); }
  constexpr int us_total() const { return popcount(us) + us_hand; }
  constexpr bool placing() const { return us_hand > 0; }
  constexpr bool flying() const { return us_hand == 0 && popcount(us) == 3; }

  friend constexpr bool operator==(const Position&, const Position&) = default;
};

struct Move {
  std::int8_t from = -1;  // -1 means placement
  std::int8_t to = -1;
  std::int8_t remove = -1;

  friend constexpr bool operator==(const Move&, const Move&) = default;
};

inline constexpr int kMaxMoves = 384;

constexpr Bits removable_pieces(Bits them) {
  Bits free = them & ~pieces_in_mills(them);
  return free ? free : them;
}

inline int generate_moves(const Position& p, Move* out) {
  int n = 0;
  const Bits empty = p.empty();
  Bits removable = 0;
  bool removable_ready = false;

  auto emit = [&](int from, int to, Bits new_us) {
    if (closes_mill(new_us, to)) {
      if (!removable_ready) {
        removable = removable_pieces(p.them);
        removable_ready = true;
      }
      if (removable) {
        for (Bits r = removable; r; r &= r - 1)
          out[n++] = Move{static_cast<std::int8_t>(from), static_cast<std::int8_t>(to),
                          static_cast<std::int8_t>(std::countr_zero(r))};
        return;
      }
    }
    out[n++] = Move{static_cast<std::int8_t>(from), static_cast<std::int8_t>(to), -1};
  };

  if (p.placing()) {
    for (Bits t = empty; t; t &= t - 1) {
      int to = std::countr_zero(t);
      emit(-1, to, p.us | bit(to));
    }
    return n;
  }

  const bool fly = p.flying();
  for (Bits f = p.us; f; f &= f - 1) {
    int from = std::countr_zero(f);
    Bits targets = fly ? empty : (kAdjacent[from] & empty);
    Bits base = p.us & ~bit(from);
    for (Bits t = targets; t; t &= t - 1) {
      int to = std::countr_zero(t);
      emit(from, to, base | bit(to));
    }
  }
  return n;
}

constexpr Position apply_move(const Position& p, Move m) {
  Bits us = p.us;
  std::uint8_t hand = p.us_hand;
  if (m.from < 0)
    --hand;
  else
    us &= ~bit(m.from);
  us |= bit(m.to);

  Bits them = p.them;
  if (m.remove >= 0) them &= ~bit(m.remove);

  return Position{them, us, p.them_hand, hand};
}

inline bool has_move(const Position& p) {
  const Bits empty = p.empty();
  if (!empty) return false;
  if (p.placing() || p.flying()) return true;
  for (Bits f = p.us; f; f &= f - 1)
    if (kAdjacent[std::countr_zero(f)] & empty) return true;
  return false;
}

inline bool is_lost(const Position& p) {
  return p.us_total() < 3 || !has_move(p);
}

}  // namespace morris
