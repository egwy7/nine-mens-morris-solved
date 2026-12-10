#pragma once

#include <morris/board.hpp>

namespace morris {

// During placement the side to move has either as many pieces in hand as the
// other side or one more. Levels are numbered by pieces left in both hands,
// s = 1 .. 2 * pieces, and level s only depends on level s - 1.
struct PlacingLevel {
  int hu;
  int ht;
};

constexpr PlacingLevel placing_level(int s) { return {(s + 1) / 2, s / 2}; }

constexpr bool placing_table_valid(int pieces, int hu, int ht, int nu, int nt) {
  return nu >= 0 && nt >= 0 && nu + hu >= 3 && nt + ht >= 3 && nu <= pieces - hu &&
         nt <= pieces - ht && nu + nt <= kPoints;
}

}  // namespace morris
