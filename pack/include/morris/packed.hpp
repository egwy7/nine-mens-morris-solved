#pragma once

#include <morris/index.hpp>
#include <morris/placing.hpp>
#include <morris/position.hpp>
#include <morris/value.hpp>

#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace morris {

// File layout, little endian:
//   "MTB1", u32 block size, u64 slots, u64 blocks, u64 overflow count,
//   u64 offsets[blocks + 1] (into the payload), u64 overflow index[], u16 overflow value[],
//   payload: one zstd frame per block.
// Each slot is one byte: the Value itself when it is below 255, otherwise 255 and the
// real value sits in the overflow list.
inline constexpr std::uint32_t kPackBlock = 1 << 16;

struct PackResult {
  std::uint64_t slots = 0;
  std::uint64_t bytes = 0;
  std::uint64_t overflow = 0;
};

PackResult pack_table(const std::vector<Value>& values, const std::string& path, int level);

class PackedTable {
 public:
  explicit PackedTable(const std::string& path);

  std::uint64_t size() const { return slots_; }
  std::uint64_t blocks() const { return offsets_.size() - 1; }
  Value get(std::uint64_t index) const;

  // all values of one block, for checking against the raw table
  void read_block(std::uint64_t block, std::vector<Value>& out) const;

 private:
  void load_block(std::uint64_t block, std::vector<std::uint8_t>& out) const;
  Value decode(std::uint64_t index, std::uint8_t byte) const;

  std::uint64_t slots_ = 0;
  std::uint32_t block_size_ = 0;
  std::uint64_t payload_start_ = 0;
  std::vector<std::uint64_t> offsets_;
  std::vector<std::uint64_t> overflow_index_;
  std::vector<Value> overflow_value_;

  mutable std::mutex mutex_;
  mutable std::ifstream file_;
  static constexpr int kCached = 4;
  mutable std::uint64_t cached_block_[kCached];
  mutable std::vector<std::uint8_t> cached_[kCached];
  mutable int next_slot_ = 0;
};

std::string moving_table_name(int nu, int nt);
std::string placing_table_name(int hu, int ht, int nu, int nt);

class PackedTablebase {
 public:
  explicit PackedTablebase(std::string dir, int pieces = kPiecesPerSide);

  int pieces() const { return pieces_; }
  Position start() const {
    return Position{0, 0, static_cast<std::uint8_t>(pieces_), static_cast<std::uint8_t>(pieces_)};
  }

  Value lookup(const Position& p) const;

 private:
  const PackedTable& table(const std::string& name) const;

  std::string dir_;
  int pieces_;
  mutable std::mutex mutex_;
  mutable std::map<std::string, std::unique_ptr<PackedTable>> tables_;
};

struct Choice {
  Move move;
  Value value;  // the value of the position for the side to move, after playing move
  bool found = false;
};

// fastest win, otherwise a draw, otherwise the slowest loss
Choice best_move(const PackedTablebase& tb, const Position& p);

}  // namespace morris
