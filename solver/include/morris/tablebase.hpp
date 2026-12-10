#pragma once

#include <morris/index.hpp>
#include <morris/position.hpp>
#include <morris/value.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace morris {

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

}  // namespace morris
