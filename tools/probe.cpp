#include <morris/packed.hpp>

#include <chrono>
#include <cstdio>
#include <random>
#include <string>

using namespace morris;

static std::string describe(Value v) {
  if (v == kDraw) return "draw";
  return std::string(is_win(v) ? "win" : "loss") + " in " + std::to_string(plies(v)) + " plies";
}

static std::string move_text(const Move& m) {
  std::string s = m.from < 0 ? "place " + std::to_string(m.to)
                             : std::to_string(m.from) + "-" + std::to_string(m.to);
  if (m.remove >= 0) s += " x" + std::to_string(m.remove);
  return s;
}

// plays random games where one side always picks the best move, to check
// it never loses from the start and to time the lookups
int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "data/packed";
  const int games = argc > 2 ? std::atoi(argv[2]) : 50;
  PackedTablebase tb(dir);

  const auto t0 = std::chrono::steady_clock::now();
  const Value root = tb.lookup(tb.start());
  const Choice first = best_move(tb, tb.start());
  const double ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("start position: %s, engine opens with %s (%.1f ms, cold)\n", describe(root).c_str(),
              move_text(first.move).c_str(), ms);

  std::mt19937 rng(2026);
  int engine_wins = 0, draws = 0, engine_losses = 0;
  double total_ms = 0;
  int moves_timed = 0;
  for (int g = 0; g < games; ++g) {
    Position p = tb.start();
    const bool engine_first = g % 2 == 0;
    bool engine_to_move = engine_first;
    int result = 0;  // +1 engine won, -1 engine lost
    for (int ply = 0; ply < 400; ++ply) {
      if (is_lost(p)) {
        result = engine_to_move ? -1 : 1;
        break;
      }
      Move m;
      if (engine_to_move) {
        const auto s = std::chrono::steady_clock::now();
        m = best_move(tb, p).move;
        total_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s).count();
        ++moves_timed;
      } else {
        Move moves[kMaxMoves];
        const int n = generate_moves(p, moves);
        m = moves[rng() % n];
      }
      p = apply_move(p, m);
      engine_to_move = !engine_to_move;
    }
    if (result > 0) ++engine_wins;
    else if (result < 0) ++engine_losses;
    else ++draws;
  }
  std::printf("%d games vs a random player: engine won %d, drew %d, lost %d\n", games, engine_wins,
              draws, engine_losses);
  std::printf("average time per engine move: %.2f ms\n", total_ms / moves_timed);
  return engine_losses ? 1 : 0;
}
