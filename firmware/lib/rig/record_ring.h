// A fixed-size queue of text records (JSON lines) that drops the oldest when it is full.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
// The Wi-Fi uplink keeps unsent samples and events in one, in PSRAM. Not thread-safe: the caller locks.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace rig {

class RecordRing {
 public:
  // buf must stay valid while the ring exists. The ring does not own it.
  RecordRing(uint8_t* buf, size_t capacity) : buf_(buf), cap_(capacity) {}

  // Adds a record. Drops the oldest records to make room. A record bigger than the ring is refused.
  bool push(const std::string& rec) {
    size_t need = rec.size() + kHeader;
    if (!buf_ || need > cap_) return false;
    while (cap_ - used_ < need) {
      dropOne();
      dropped_++;
    }
    uint32_t len = (uint32_t)rec.size();
    write(tail_, reinterpret_cast<const uint8_t*>(&len), kHeader);
    write((tail_ + kHeader) % cap_, reinterpret_cast<const uint8_t*>(rec.data()), rec.size());
    tail_ = (tail_ + need) % cap_;
    used_ += need;
    count_++;
    next_++;
    return true;
  }

  // Up to max_n records, oldest first, while their total size stays under max_bytes (at least one).
  // first is the sequence number of the oldest. Hand it to ack() with the number sent.
  std::vector<std::string> peek(size_t max_n, size_t max_bytes, uint64_t& first) const {
    std::vector<std::string> out;
    first = next_ - count_;
    size_t pos = head_, bytes = 0;
    for (size_t i = 0; i < count_ && out.size() < max_n; i++) {
      uint32_t len;
      read(pos, reinterpret_cast<uint8_t*>(&len), kHeader);
      if (!out.empty() && bytes + len > max_bytes) break;
      std::string rec(len, '\0');
      read((pos + kHeader) % cap_, reinterpret_cast<uint8_t*>(&rec[0]), len);
      out.push_back(std::move(rec));
      bytes += len;
      pos = (pos + kHeader + len) % cap_;
    }
    return out;
  }

  // Removes the records that were sent: sequence numbers first .. first + n - 1. Records that
  // were already dropped to make room count as removed.
  void ack(uint64_t first, size_t n) {
    uint64_t end = first + n;
    while (count_ > 0 && next_ - count_ < end) dropOne();
  }

  size_t count() const { return count_; }
  size_t bytes() const { return used_; }
  uint64_t dropped() const { return dropped_; }  // records lost because the ring was full

 private:
  static constexpr size_t kHeader = sizeof(uint32_t);

  void dropOne() {
    uint32_t len;
    read(head_, reinterpret_cast<uint8_t*>(&len), kHeader);
    head_ = (head_ + kHeader + len) % cap_;
    used_ -= kHeader + len;
    count_--;
  }
  void write(size_t pos, const uint8_t* src, size_t n) {
    size_t first = std::min(n, cap_ - pos);
    std::memcpy(buf_ + pos, src, first);
    std::memcpy(buf_, src + first, n - first);
  }
  void read(size_t pos, uint8_t* dst, size_t n) const {
    size_t first = std::min(n, cap_ - pos);
    std::memcpy(dst, buf_ + pos, first);
    std::memcpy(dst + first, buf_, n - first);
  }

  uint8_t* buf_;
  size_t cap_;
  size_t head_ = 0, tail_ = 0, used_ = 0, count_ = 0;
  uint64_t next_ = 0, dropped_ = 0;
};

}  // namespace rig
