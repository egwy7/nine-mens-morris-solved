// Line based engine for the web server. Each input line is a position:
//   <white bits> <black bits> <white in hand> <black in hand> <w|b>
// and each output line is JSON with the position's value and every legal move,
// the position it leads to and what that move is worth for the side playing it.

#include <morris/packed.hpp>

#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>

using namespace morris;

namespace {

struct State {
  Bits white = 0, black = 0;
  int white_hand = 0, black_hand = 0;
  bool white_to_move = true;
};

Position to_position(const State& s) {
  if (s.white_to_move)
    return Position{s.white, s.black, static_cast<std::uint8_t>(s.white_hand),
                    static_cast<std::uint8_t>(s.black_hand)};
  return Position{s.black, s.white, static_cast<std::uint8_t>(s.black_hand),
                  static_cast<std::uint8_t>(s.white_hand)};
}

// p was reached by the side in `mover` moving; now the other side is to move
State to_state(const Position& p, bool white_moved) {
  State s;
  s.white_to_move = white_moved ? false : true;
  if (s.white_to_move) {
    s.white = p.us, s.black = p.them, s.white_hand = p.us_hand, s.black_hand = p.them_hand;
  } else {
    s.black = p.us, s.white = p.them, s.black_hand = p.us_hand, s.white_hand = p.them_hand;
  }
  return s;
}

void put_value(std::ostringstream& out, Value v) {
  if (v == kDraw)
    out << "\"result\":\"draw\",\"plies\":0";
  else
    out << "\"result\":\"" << (is_win(v) ? "win" : "loss") << "\",\"plies\":" << plies(v);
}

void put_state(std::ostringstream& out, const State& s) {
  out << "{\"white\":" << s.white << ",\"black\":" << s.black << ",\"whiteHand\":" << s.white_hand
      << ",\"blackHand\":" << s.black_hand << ",\"turn\":\"" << (s.white_to_move ? 'w' : 'b')
      << "\"}";
}

bool parse(const std::string& line, State& s) {
  std::istringstream in(line);
  unsigned long long w, b;
  int wh, bh;
  char turn;
  if (!(in >> w >> b >> wh >> bh >> turn)) return false;
  if (w > kFull || b > kFull || (w & b) || wh < 0 || bh < 0 || wh > 9 || bh > 9) return false;
  if (popcount(static_cast<Bits>(w)) + wh > 9 || popcount(static_cast<Bits>(b)) + bh > 9)
    return false;
  if (turn != 'w' && turn != 'b') return false;
  s.white = static_cast<Bits>(w);
  s.black = static_cast<Bits>(b);
  s.white_hand = wh;
  s.black_hand = bh;
  s.white_to_move = turn == 'w';
  // during placement the side to move has as many pieces left as the other or one more
  const int mine = s.white_to_move ? wh : bh, theirs = s.white_to_move ? bh : wh;
  if ((mine || theirs) && mine != theirs && mine != theirs + 1) return false;
  // the side that just moved can't be below 3 pieces, the game would have ended before
  const Position p = to_position(s);
  if (popcount(p.them) + p.them_hand < 3) return false;
  return true;
}

std::string analyze(const PackedTablebase& tb, const State& s) {
  const Position p = to_position(s);
  std::ostringstream out;
  out << "{\"over\":" << (is_lost(p) ? "true" : "false") << ",";
  put_value(out, tb.lookup(p));
  out << ",\"moves\":[";
  if (!is_lost(p)) {
    Move moves[kMaxMoves];
    const int n = generate_moves(p, moves);
    for (int i = 0; i < n; ++i) {
      const Position c = apply_move(p, moves[i]);
      const Value cv = tb.lookup(c);
      const Value mine = cv == kDraw ? kDraw : from_plies(plies(cv) + 1);
      if (i) out << ",";
      out << "{\"from\":" << int(moves[i].from) << ",\"to\":" << int(moves[i].to)
          << ",\"remove\":" << int(moves[i].remove) << ",";
      put_value(out, mine);
      out << ",\"state\":";
      put_state(out, to_state(c, s.white_to_move));
      out << "}";
    }
  }
  out << "]}";
  return out.str();
}

}  // namespace

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "data/packed";
  PackedTablebase tb(dir);
  std::ios::sync_with_stdio(false);

  std::string line;
  while (std::getline(std::cin, line)) {
    if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
    State s;
    std::string reply;
    if (!parse(line, s)) {
      reply = "{\"error\":\"bad position\"}";
    } else {
      try {
        reply = analyze(tb, s);
      } catch (const std::exception& e) {
        std::string msg;
        for (const char* c = e.what(); *c; ++c) {
          if (*c == '"' || *c == '\\') msg += '\\';
          msg += *c;
        }
        reply = "{\"error\":\"" + msg + "\"}";
      }
    }
    std::cout << reply << '\n' << std::flush;
  }
  return 0;
}
