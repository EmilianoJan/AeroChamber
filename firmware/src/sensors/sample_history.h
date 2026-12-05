#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace aerochamber {

template <typename Record, size_t PageCapacity>
struct HistoryPage {
  std::array<Record, PageCapacity> records;
  size_t count = 0;
  uint32_t oldest = 0;
  uint32_t newest = 0;
  uint32_t lost = 0;
  uint32_t overwritten = 0;
  bool hasRecords = false;
  bool hasMore = false;
  bool invalidCursor = false;
};

template <typename Record, size_t Capacity, size_t PageCapacity>
class SampleHistory {
 public:
  void append(const Record& record) {
    records_[next_] = record;
    next_ = (next_ + 1) % Capacity;
    if (count_ < Capacity) {
      ++count_;
    } else {
      ++overwritten_;
    }
  }

  HistoryPage<Record, PageCapacity> page(bool hasCursor, uint32_t cursor) const {
    HistoryPage<Record, PageCapacity> result;
    result.overwritten = overwritten_;
    if (count_ == 0) return result;

    const size_t first = (next_ + Capacity - count_) % Capacity;
    result.hasRecords = true;
    result.oldest = records_[first].sampleNumber;
    result.newest = records_[(next_ + Capacity - 1) % Capacity].sampleNumber;
    size_t start = 0;
    if (hasCursor) {
      const uint32_t offset = cursor - result.oldest;
      if (offset < count_) {
        start = static_cast<size_t>(offset) + 1;
      } else if (offset >= 0x80000000UL) {
        result.lost = result.oldest - cursor - 1;
      } else {
        result.invalidCursor = true;
        return result;
      }
    }

    const size_t available = count_ - start;
    result.count = available < PageCapacity ? available : PageCapacity;
    for (size_t i = 0; i < result.count; ++i) {
      result.records[i] = records_[(first + start + i) % Capacity];
    }
    result.hasMore = available > result.count;
    return result;
  }

 private:
  std::array<Record, Capacity> records_{};
  size_t next_ = 0;
  size_t count_ = 0;
  uint32_t overwritten_ = 0;
};

}  // namespace aerochamber
