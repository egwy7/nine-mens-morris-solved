#pragma once

#include <morris/index.hpp>
#include <morris/placing.hpp>
#include <morris/position.hpp>
#include <morris/value.hpp>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace morris {

// the value a position must have given the values of its children
template <class Lookup>
Value value_from_children(const Position& p, Lookup&& lookup) {
  Move moves[kMaxMoves];
  const int n = generate_moves(p, moves);
  if (n == 0) return from_plies(0);
  int fastest_win = -1, slowest_loss = -1;
  bool any_draw = false;
  for (int m = 0; m < n; ++m) {
    const Value cv = lookup(apply_move(p, moves[m]));
    if (cv == kDraw)
      any_draw = true;
    else if (is_loss(cv))
      fastest_win = fastest_win < 0 ? plies(cv) + 1 : std::min(fastest_win, plies(cv) + 1);
    else
      slowest_loss = std::max(slowest_loss, plies(cv) + 1);
  }
  if (fastest_win >= 0) return from_plies(fastest_win);
  if (any_draw) return kDraw;
  return from_plies(slowest_loss);
}

struct TableStats {
  std::uint64_t positions = 0;  // distinct positions, symmetric copies counted once
  std::uint64_t wins = 0;
  std::uint64_t losses = 0;
  std::uint64_t draws = 0;
  int longest_win = 0;
  int longest_loss = 0;
};

// moving phase only: no pieces in hand, 3..9 pieces each
class MovingTablebase {
 public:
  static constexpr int kMin = 3;
  static constexpr int kMax = 9;

  struct Table {
    Table(int nu, int nt) : sub(nu, nt), v(sub.size(), kDraw) {}
    Subspace sub;
    std::vector<Value> v;
  };

  using Log = std::function<void(const std::string&)>;

  bool has(int nu, int nt) const { return tables_[nu][nt] != nullptr; }
  const Table& table(int nu, int nt) const { return *tables_[nu][nt]; }

  Value lookup(Bits us, Bits them) const {
    int nu = popcount(us);
    if (nu < kMin) return from_plies(0);
    const Table& t = *tables_[nu][popcount(them)];
    return t.v[t.sub.index_of(us, them)];
  }

  // solves (a, b) and (b, a) together; needs every pair with fewer pieces
  void solve_pair(int a, int b, const Log& log = {});
  void solve_up_to(int max_total, const Log& log = {});

  // checks every slot against the values of its children; returns the number of bad slots
  std::uint64_t verify(int nu, int nt) const;
  TableStats stats(int nu, int nt) const;

  bool save(int nu, int nt, const std::string& dir) const;
  bool load(int nu, int nt, const std::string& dir);

 private:
  Value decide(const Table& t, std::uint64_t i, int k) const;

  std::unique_ptr<Table> tables_[kMax + 1][kMax + 1];
  int longest_ = 0;
  int exits_longest_ = 0;
};

// placement phase for a game with `pieces` pieces a side, on top of a solved moving phase
class PlacingTablebase {
 public:
  using Table = MovingTablebase::Table;
  using Log = MovingTablebase::Log;

  PlacingTablebase(const MovingTablebase& moving, int pieces) : moving_(moving), pieces_(pieces) {}

  int pieces() const { return pieces_; }
  Position start() const {
    return Position{0, 0, static_cast<std::uint8_t>(pieces_), static_cast<std::uint8_t>(pieces_)};
  }

  bool has(int hu, int ht, int nu, int nt) const { return tables_.count({hu, ht, nu, nt}) != 0; }
  const Table& table(int hu, int ht, int nu, int nt) const {
    return *tables_.at({hu, ht, nu, nt});
  }

  Value lookup(const Position& p) const {
    if (p.us_total() < 3) return from_plies(0);
    if (p.us_hand == 0 && p.them_hand == 0) return moving_.lookup(p.us, p.them);
    const Table& t = table(p.us_hand, p.them_hand, popcount(p.us), popcount(p.them));
    return t.v[t.sub.index_of(p.us, p.them)];
  }

  void solve(const Log& log = {});
  std::uint64_t verify() const;
  bool save(const std::string& dir) const;

  template <class F>
  void for_each_table(F&& f) const {
    for (const auto& [key, t] : tables_) {
      const auto [hu, ht, nu, nt] = key;
      f(hu, ht, nu, nt, *t);
    }
  }

 private:
  const MovingTablebase& moving_;
  int pieces_;
  std::map<std::tuple<int, int, int, int>, std::unique_ptr<Table>> tables_;
};

}  // namespace morris
