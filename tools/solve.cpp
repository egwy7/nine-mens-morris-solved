#include <morris/tablebase.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace morris;

static void usage() {
  std::fprintf(stderr, "usage: solve <max total pieces> [--verify] [--out DIR]\n");
}

int main(int argc, char** argv) {
  if (argc < 2) {
    usage();
    return 1;
  }
  const int max_total = std::atoi(argv[1]);
  bool verify = false;
  std::string out;
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--verify"))
      verify = true;
    else if (!std::strcmp(argv[i], "--out") && i + 1 < argc)
      out = argv[++i];
    else {
      usage();
      return 1;
    }
  }

  MovingTablebase tb;
  const auto start = std::chrono::steady_clock::now();
  tb.solve_up_to(max_total, [](const std::string& msg) { std::printf("%s\n", msg.c_str()); });
  std::printf("total %.1fs\n\n",
              std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());

  std::printf("%-5s %13s %13s %13s %13s %8s %8s %s\n", "table", "positions", "wins", "losses",
              "draws", "max win", "max loss", verify ? "verify" : "");
  std::uint64_t bad_total = 0;
  for (int nu = MovingTablebase::kMin; nu <= MovingTablebase::kMax; ++nu) {
    for (int nt = MovingTablebase::kMin; nt <= MovingTablebase::kMax; ++nt) {
      if (!tb.has(nu, nt)) continue;
      TableStats s = tb.stats(nu, nt);
      std::string check;
      if (verify) {
        std::uint64_t bad = tb.verify(nu, nt);
        bad_total += bad;
        check = bad ? std::to_string(bad) + " BAD" : "ok";
      }
      char name[8];
      std::snprintf(name, sizeof name, "%dv%d", nu, nt);
      std::printf("%-5s %13llu %13llu %13llu %13llu %8d %8d %s\n", name,
                  (unsigned long long)s.positions, (unsigned long long)s.wins,
                  (unsigned long long)s.losses, (unsigned long long)s.draws, s.longest_win,
                  s.longest_loss, check.c_str());
      if (!out.empty() && !tb.save(nu, nt, out)) {
        std::fprintf(stderr, "could not write %s to %s\n", name, out.c_str());
        return 1;
      }
    }
  }
  return bad_total ? 1 : 0;
}
