#pragma once

#include <cstdint>

namespace morris {

// 0 = draw (or not known yet while solving), otherwise plies to the end + 1.
// even plies: side to move loses, odd plies: side to move wins.
using Value = std::uint16_t;

inline constexpr Value kDraw = 0;

constexpr Value from_plies(int plies) { return static_cast<Value>(plies + 1); }
constexpr int plies(Value v) { return v - 1; }
constexpr bool is_win(Value v) { return v != kDraw && plies(v) % 2 == 1; }
constexpr bool is_loss(Value v) { return v != kDraw && plies(v) % 2 == 0; }

}  // namespace morris
