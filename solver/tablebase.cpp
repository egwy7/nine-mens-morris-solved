#include <morris/tablebase.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

namespace morris {

namespace {

template <class F>
void parallel_for(std::uint64_t n, F&& body) {
  const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
  constexpr std::uint64_t kBlock = 1 << 14;
  std::atomic<std::uint64_t> next{0};
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < threads; ++t) {
    pool.emplace_back([&, t] {
      for (;;) {
        std::uint64_t begin = next.fetch_add(kBlock);
        if (begin >= n) break;
        body(t, begin, std::min(n, begin + kBlock));
      }
    });
  }
  for (auto& th : pool) th.join();
}

unsigned thread_count() { return std::max(1u, std::thread::hardware_concurrency()); }

std::string file_name(int nu, int nt) {
  return "moving_" + std::to_string(nu) + "_" + std::to_string(nt) + ".bin";
}

}  // namespace

Value MovingTablebase::decide(const Table& t, std::uint64_t i, int k) const {
  Bits us, them;
  t.sub.position_at(i, us, them);
  const Position p{us, them, 0, 0};

  Move moves[kMaxMoves];
  const int n = generate_moves(p, moves);
  if (n == 0) return k == 0 ? from_plies(0) : kDraw;
  if (k == 0) return kDraw;

  // a child reaches level j in sweep j and we only read it from sweep j + 1 on,
  // so anything above k - 1 is still unsettled from our point of view
  bool all_children_win = true;
  for (int m = 0; m < n; ++m) {
    const Position c = apply_move(p, moves[m]);
    const Value cv = lookup(c.us, c.them);
    if (cv == kDraw || plies(cv) > k - 1) {
      all_children_win = false;
      continue;
    }
    if (is_loss(cv)) return from_plies(k);
  }
  return all_children_win ? from_plies(k) : kDraw;
}

void MovingTablebase::solve_pair(int a, int b, const Log& log) {
  const auto start = std::chrono::steady_clock::now();

  std::vector<Table*> pair;
  tables_[a][b] = std::make_unique<Table>(a, b);
  pair.push_back(tables_[a][b].get());
  if (a != b) {
    tables_[b][a] = std::make_unique<Table>(b, a);
    pair.push_back(tables_[b][a].get());
  }

  struct Update {
    Table* table;
    std::uint64_t index;
    Value value;
  };

  int sweeps = 0;
  for (int k = 0;; ++k) {
    std::vector<std::vector<Update>> found(thread_count());
    for (Table* t : pair) {
      parallel_for(t->v.size(), [&](unsigned tid, std::uint64_t begin, std::uint64_t end) {
        for (std::uint64_t i = begin; i < end; ++i) {
          if (t->v[i] != kDraw) continue;
          if (Value v = decide(*t, i, k)) found[tid].push_back({t, i, v});
        }
      });
    }

    std::uint64_t changed = 0;
    for (auto& list : found) {
      for (const Update& u : list) u.table->v[u.index] = u.value;
      changed += list.size();
    }
    if (changed) longest_ = std::max(longest_, k);
    sweeps = k + 1;

    // nothing new at level k and no smaller table has anything at k or beyond:
    // level k + 1 can't get anything either, and so on
    if (changed == 0 && k > 0 && k > exits_longest_) break;
  }

  exits_longest_ = longest_;

  if (log) {
    const double secs =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    char buf[128];
    std::snprintf(buf, sizeof buf, "solved %dv%d%s in %.1fs, %d sweeps", a, b,
                  a != b ? (" + " + std::to_string(b) + "v" + std::to_string(a)).c_str() : "",
                  secs, sweeps);
    log(buf);
  }
}

void MovingTablebase::solve_up_to(int max_total, const Log& log) {
  for (int total = 2 * kMin; total <= max_total; ++total)
    for (int a = kMin; a <= kMax; ++a) {
      int b = total - a;
      if (b < a || b > kMax) continue;
      solve_pair(a, b, log);
    }
}

std::uint64_t MovingTablebase::verify(int nu, int nt) const {
  const Table& t = table(nu, nt);
  std::atomic<std::uint64_t> bad{0};
  parallel_for(t.v.size(), [&](unsigned, std::uint64_t begin, std::uint64_t end) {
    std::uint64_t local = 0;
    for (std::uint64_t i = begin; i < end; ++i) {
      Bits us, them;
      t.sub.position_at(i, us, them);
      const Value expected = value_from_children(
          Position{us, them, 0, 0}, [&](const Position& c) { return lookup(c.us, c.them); });
      if (t.v[i] != expected) ++local;
    }
    bad += local;
  });
  return bad;
}

TableStats MovingTablebase::stats(int nu, int nt) const {
  const Table& t = table(nu, nt);
  std::vector<TableStats> per(thread_count());
  parallel_for(t.v.size(), [&](unsigned tid, std::uint64_t begin, std::uint64_t end) {
    TableStats& s = per[tid];
    for (std::uint64_t i = begin; i < end; ++i) {
      Bits us, them;
      t.sub.position_at(i, us, them);
      if (t.sub.index_of(us, them) != i) continue;
      ++s.positions;
      const Value v = t.v[i];
      if (v == kDraw) {
        ++s.draws;
      } else if (is_win(v)) {
        ++s.wins;
        s.longest_win = std::max(s.longest_win, plies(v));
      } else {
        ++s.losses;
        s.longest_loss = std::max(s.longest_loss, plies(v));
      }
    }
  });
  TableStats total;
  for (const TableStats& s : per) {
    total.positions += s.positions;
    total.wins += s.wins;
    total.losses += s.losses;
    total.draws += s.draws;
    total.longest_win = std::max(total.longest_win, s.longest_win);
    total.longest_loss = std::max(total.longest_loss, s.longest_loss);
  }
  return total;
}

bool MovingTablebase::save(int nu, int nt, const std::string& dir) const {
  std::filesystem::create_directories(dir);
  std::ofstream out(std::filesystem::path(dir) / file_name(nu, nt), std::ios::binary);
  const auto& v = table(nu, nt).v;
  out.write(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(Value));
  return static_cast<bool>(out);
}

bool MovingTablebase::load(int nu, int nt, const std::string& dir) {
  std::ifstream in(std::filesystem::path(dir) / file_name(nu, nt), std::ios::binary);
  if (!in) return false;
  auto t = std::make_unique<Table>(nu, nt);
  in.read(reinterpret_cast<char*>(t->v.data()), t->v.size() * sizeof(Value));
  if (!in) return false;
  for (Value v : t->v) longest_ = std::max(longest_, v == kDraw ? 0 : plies(v));
  exits_longest_ = longest_;
  tables_[nu][nt] = std::move(t);
  return true;
}

void PlacingTablebase::solve(const Log& log) {
  for (int s = 1; s <= 2 * pieces_; ++s) {
    const auto start = std::chrono::steady_clock::now();
    const PlacingLevel level = placing_level(s);
    const int hu = level.hu, ht = level.ht;
    std::uint64_t slots = 0;
    for (int nu = 0; nu <= pieces_; ++nu) {
      for (int nt = 0; nt <= pieces_; ++nt) {
        if (!placing_table_valid(pieces_, hu, ht, nu, nt)) continue;
        auto t = std::make_unique<Table>(nu, nt);
        parallel_for(t->v.size(), [&](unsigned, std::uint64_t begin, std::uint64_t end) {
          for (std::uint64_t i = begin; i < end; ++i) {
            Bits us, them;
            t->sub.position_at(i, us, them);
            const Position p{us, them, static_cast<std::uint8_t>(hu),
                             static_cast<std::uint8_t>(ht)};
            t->v[i] = value_from_children(p, [&](const Position& c) { return lookup(c); });
          }
        });
        slots += t->v.size();
        tables_[{hu, ht, nu, nt}] = std::move(t);
      }
    }
    if (log) {
      char buf[128];
      std::snprintf(buf, sizeof buf, "placing level %d/%d in hand: %llu slots, %.1fs", hu, ht,
                    (unsigned long long)slots,
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
      log(buf);
    }
  }
}

std::uint64_t PlacingTablebase::verify() const {
  std::atomic<std::uint64_t> bad{0};
  for (const auto& entry : tables_) {
    const int hu = std::get<0>(entry.first), ht = std::get<1>(entry.first);
    const Table& t = *entry.second;
    parallel_for(t.v.size(), [&](unsigned, std::uint64_t begin, std::uint64_t end) {
      std::uint64_t local = 0;
      for (std::uint64_t i = begin; i < end; ++i) {
        Bits us, them;
        t.sub.position_at(i, us, them);
        const Position p{us, them, static_cast<std::uint8_t>(hu), static_cast<std::uint8_t>(ht)};
        if (t.v[i] != value_from_children(p, [&](const Position& c) { return lookup(c); }))
          ++local;
      }
      bad += local;
    });
  }
  return bad;
}

bool PlacingTablebase::save(const std::string& dir) const {
  std::filesystem::create_directories(dir);
  for (const auto& [key, t] : tables_) {
    const auto [hu, ht, nu, nt] = key;
    const std::string name = "placing_" + std::to_string(hu) + "_" + std::to_string(ht) + "_" +
                             std::to_string(nu) + "_" + std::to_string(nt) + ".bin";
    std::ofstream out(std::filesystem::path(dir) / name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(t->v.data()), t->v.size() * sizeof(Value));
    if (!out) return false;
  }
  return true;
}

}  // namespace morris
