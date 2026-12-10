#include <morris/packed.hpp>

#include <zstd.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <thread>

namespace morris {

namespace {

constexpr char kMagic[4] = {'M', 'T', 'B', '1'};

template <class T>
void write_one(std::ofstream& out, const T& v) {
  out.write(reinterpret_cast<const char*>(&v), sizeof v);
}

template <class T>
void write_all(std::ofstream& out, const std::vector<T>& v) {
  out.write(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(T));
}

template <class T>
void read_one(std::ifstream& in, T& v) {
  in.read(reinterpret_cast<char*>(&v), sizeof v);
}

template <class T>
void read_all(std::ifstream& in, std::vector<T>& v) {
  in.read(reinterpret_cast<char*>(v.data()), v.size() * sizeof(T));
}

}  // namespace

PackResult pack_table(const std::vector<Value>& values, const std::string& path, int level) {
  const std::uint64_t slots = values.size();
  const std::uint64_t blocks = (slots + kPackBlock - 1) / kPackBlock;

  std::vector<std::uint64_t> overflow_index;
  std::vector<Value> overflow_value;
  for (std::uint64_t i = 0; i < slots; ++i)
    if (values[i] >= 255) {
      overflow_index.push_back(i);
      overflow_value.push_back(values[i]);
    }

  std::vector<std::vector<std::uint8_t>> frames(blocks);
  std::atomic<std::uint64_t> next{0};
  std::atomic<bool> failed{false};
  const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < threads; ++t) {
    pool.emplace_back([&] {
      ZSTD_CCtx* ctx = ZSTD_createCCtx();
      std::vector<std::uint8_t> bytes(kPackBlock);
      for (std::uint64_t b; (b = next.fetch_add(1)) < blocks;) {
        const std::uint64_t begin = b * kPackBlock;
        const std::uint64_t n = std::min<std::uint64_t>(kPackBlock, slots - begin);
        for (std::uint64_t i = 0; i < n; ++i) {
          const Value v = values[begin + i];
          bytes[i] = static_cast<std::uint8_t>(v >= 255 ? 255 : v);
        }
        auto& frame = frames[b];
        frame.resize(ZSTD_compressBound(n));
        const std::size_t got = ZSTD_compressCCtx(ctx, frame.data(), frame.size(), bytes.data(), n, level);
        if (ZSTD_isError(got)) {
          failed = true;
          break;
        }
        frame.resize(got);
      }
      ZSTD_freeCCtx(ctx);
    });
  }
  for (auto& th : pool) th.join();
  if (failed) throw std::runtime_error("zstd compression failed for " + path);

  std::vector<std::uint64_t> offsets(blocks + 1, 0);
  for (std::uint64_t b = 0; b < blocks; ++b) offsets[b + 1] = offsets[b] + frames[b].size();

  const std::filesystem::path tmp = path + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary);
    out.write(kMagic, 4);
    write_one(out, kPackBlock);
    write_one(out, slots);
    write_one(out, blocks);
    write_one(out, static_cast<std::uint64_t>(overflow_index.size()));
    write_all(out, offsets);
    write_all(out, overflow_index);
    write_all(out, overflow_value);
    for (const auto& frame : frames) write_all(out, frame);
    if (!out) throw std::runtime_error("could not write " + tmp.string());
  }
  std::filesystem::rename(tmp, path);

  PackResult r;
  r.slots = slots;
  r.bytes = std::filesystem::file_size(path);
  r.overflow = overflow_index.size();
  return r;
}

PackedTable::PackedTable(const std::string& path) : file_(path, std::ios::binary) {
  if (!file_) throw std::runtime_error("cannot open " + path);
  char magic[4];
  file_.read(magic, 4);
  if (!file_ || std::memcmp(magic, kMagic, 4) != 0) throw std::runtime_error("not a table: " + path);

  std::uint64_t blocks = 0, overflow = 0;
  read_one(file_, block_size_);
  read_one(file_, slots_);
  read_one(file_, blocks);
  read_one(file_, overflow);
  offsets_.resize(blocks + 1);
  read_all(file_, offsets_);
  overflow_index_.resize(overflow);
  overflow_value_.resize(overflow);
  read_all(file_, overflow_index_);
  read_all(file_, overflow_value_);
  if (!file_) throw std::runtime_error("truncated header: " + path);
  payload_start_ = static_cast<std::uint64_t>(file_.tellg());

  for (int i = 0; i < kCached; ++i) cached_block_[i] = ~std::uint64_t{0};
}

void PackedTable::load_block(std::uint64_t block, std::vector<std::uint8_t>& out) const {
  const std::uint64_t begin = offsets_[block], end = offsets_[block + 1];
  std::vector<char> frame(end - begin);
  file_.clear();
  file_.seekg(static_cast<std::streamoff>(payload_start_ + begin));
  file_.read(frame.data(), static_cast<std::streamsize>(frame.size()));
  if (!file_) throw std::runtime_error("read failed");

  const std::uint64_t n = std::min<std::uint64_t>(block_size_, slots_ - block * block_size_);
  out.resize(n);
  const std::size_t got = ZSTD_decompress(out.data(), n, frame.data(), frame.size());
  if (ZSTD_isError(got) || got != n) throw std::runtime_error("corrupt block");
}

Value PackedTable::decode(std::uint64_t index, std::uint8_t byte) const {
  if (byte != 255) return byte;
  auto it = std::lower_bound(overflow_index_.begin(), overflow_index_.end(), index);
  return overflow_value_[it - overflow_index_.begin()];
}

Value PackedTable::get(std::uint64_t index) const {
  const std::uint64_t block = index / block_size_;
  std::lock_guard lock(mutex_);
  int slot = -1;
  for (int i = 0; i < kCached; ++i)
    if (cached_block_[i] == block) slot = i;
  if (slot < 0) {
    slot = next_slot_;
    next_slot_ = (next_slot_ + 1) % kCached;
    cached_block_[slot] = ~std::uint64_t{0};
    load_block(block, cached_[slot]);
    cached_block_[slot] = block;
  }
  return decode(index, cached_[slot][index - block * block_size_]);
}

void PackedTable::read_block(std::uint64_t block, std::vector<Value>& out) const {
  std::vector<std::uint8_t> bytes;
  {
    std::lock_guard lock(mutex_);
    load_block(block, bytes);
  }
  out.resize(bytes.size());
  const std::uint64_t base = block * block_size_;
  for (std::size_t i = 0; i < bytes.size(); ++i) out[i] = decode(base + i, bytes[i]);
}

std::string moving_table_name(int nu, int nt) {
  return "moving_" + std::to_string(nu) + "_" + std::to_string(nt) + ".mtb";
}

std::string placing_table_name(int hu, int ht, int nu, int nt) {
  return "placing_" + std::to_string(hu) + "_" + std::to_string(ht) + "_" + std::to_string(nu) +
         "_" + std::to_string(nt) + ".mtb";
}

PackedTablebase::PackedTablebase(std::string dir, int pieces) : dir_(std::move(dir)), pieces_(pieces) {}

const PackedTable& PackedTablebase::table(const std::string& name) const {
  std::lock_guard lock(mutex_);
  auto& slot = tables_[name];
  if (!slot) slot = std::make_unique<PackedTable>((std::filesystem::path(dir_) / name).string());
  return *slot;
}

Value PackedTablebase::lookup(const Position& p) const {
  if (p.us_total() < 3) return from_plies(0);
  const int nu = popcount(p.us), nt = popcount(p.them);
  const std::string name = p.us_hand == 0 && p.them_hand == 0
                               ? moving_table_name(nu, nt)
                               : placing_table_name(p.us_hand, p.them_hand, nu, nt);
  return table(name).get(Subspace(nu, nt).index_of(p.us, p.them));
}

Choice best_move(const PackedTablebase& tb, const Position& p) {
  Choice best;
  if (is_lost(p)) return best;
  Move moves[kMaxMoves];
  const int n = generate_moves(p, moves);

  // rank: wins first (fewer plies better), then draws, then losses (more plies better)
  auto rank = [](Value v) -> long {
    if (v == kDraw) return 0;
    if (is_win(v)) return 100000 - plies(v);
    return -100000 + plies(v);
  };

  for (int i = 0; i < n; ++i) {
    const Value cv = tb.lookup(apply_move(p, moves[i]));
    Value mine;
    if (cv == kDraw)
      mine = kDraw;
    else
      mine = from_plies(plies(cv) + 1);
    if (!best.found || rank(mine) > rank(best.value)) {
      best.move = moves[i];
      best.value = mine;
      best.found = true;
    }
  }
  return best;
}

}  // namespace morris
