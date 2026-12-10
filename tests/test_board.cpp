#include <morris/board.hpp>

#include "check.hpp"

using namespace morris;

static void adjacency() {
  int degree_sum = 0;
  for (int a = 0; a < kPoints; ++a) {
    CHECK((kAdjacent[a] & bit(a)) == 0);
    for (int b = 0; b < kPoints; ++b)
      CHECK(((kAdjacent[a] >> b) & 1) == ((kAdjacent[b] >> a) & 1));
    degree_sum += popcount(kAdjacent[a]);
  }
  CHECK_EQ(degree_sum, 64);

  CHECK_EQ(kAdjacent[0], bit(1) | bit(9));
  CHECK_EQ(kAdjacent[4], bit(1) | bit(3) | bit(5) | bit(7));
  CHECK_EQ(kAdjacent[10], bit(3) | bit(9) | bit(11) | bit(18));
  CHECK_EQ(kAdjacent[23], bit(14) | bit(22));
}

static void mills() {
  Bits seen = 0;
  for (Bits m : kMillMask) {
    CHECK_EQ(popcount(m), 3);
    seen |= m;
  }
  CHECK_EQ(seen, kFull);

  for (int sq = 0; sq < kPoints; ++sq) {
    int in = 0;
    for (Bits m : kMillMask) in += (m >> sq) & 1;
    CHECK_EQ(in, 2);
  }

  CHECK(closes_mill(bit(0) | bit(1), 2));
  CHECK(closes_mill(bit(9) | bit(21), 0));
  CHECK(!closes_mill(bit(0) | bit(2), 9));
  CHECK(!closes_mill(bit(11) | bit(12), 7));

  Bits own = bit(0) | bit(1) | bit(2) | bit(9) | bit(13);
  CHECK_EQ(pieces_in_mills(own), bit(0) | bit(1) | bit(2));
}

int main() {
  adjacency();
  mills();
  return finish();
}
