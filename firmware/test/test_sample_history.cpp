#include <cassert>
#include <cstdint>
#include <limits>

#include "../src/sensors/sample_history.h"

struct Record {
  uint32_t sampleNumber;
};

int main() {
  aerochamber::SampleHistory<Record, 5, 2> history;
  assert(!history.page(false, 0).hasRecords);
  for (uint32_t i = 1; i <= 5; ++i) history.append({i});

  auto page = history.page(false, 0);
  assert(page.count == 2 && page.records[0].sampleNumber == 1);
  assert(page.oldest == 1 && page.newest == 5 && page.hasMore);
  page = history.page(true, 2);
  assert(page.count == 2 && page.records[0].sampleNumber == 3 && page.hasMore);
  page = history.page(true, 4);
  assert(page.count == 1 && page.records[0].sampleNumber == 5 && !page.hasMore);
  assert(history.page(true, 5).count == 0);
  assert(history.page(true, 6).invalidCursor);

  history.append({6});
  history.append({7});
  page = history.page(true, 1);
  assert(page.oldest == 3 && page.newest == 7 && page.overwritten == 2);
  assert(page.lost == 1 && page.records[0].sampleNumber == 3);
  assert(history.page(true, 2).lost == 0);

  aerochamber::SampleHistory<Record, 5, 2> wrapping;
  const uint32_t max = std::numeric_limits<uint32_t>::max();
  for (uint32_t i : {max - 2, max - 1, max, 0U, 1U}) wrapping.append({i});
  page = wrapping.page(true, max);
  assert(page.count == 2 && page.records[0].sampleNumber == 0 &&
         page.records[1].sampleNumber == 1 && !page.hasMore);
  wrapping.append({2});
  page = wrapping.page(true, max - 2);
  assert(page.lost == 0 && page.records[0].sampleNumber == max - 1);
  wrapping.append({3});
  page = wrapping.page(true, max - 2);
  assert(page.lost == 1 && page.records[0].sampleNumber == max);
  assert(wrapping.page(true, 4).invalidCursor);

  aerochamber::SampleHistory<Record, 500, 50> tenSeconds;
  for (uint32_t i = 1; i <= 500; ++i) tenSeconds.append({i});
  uint32_t cursor = 0;
  for (unsigned i = 0; i < 10; ++i) {
    auto block = tenSeconds.page(i != 0, cursor);
    assert(block.count == 50 && block.lost == 0);
    assert(block.hasMore == (i != 9));
    cursor = block.records[block.count - 1].sampleNumber;
  }
  assert(cursor == 500);
  for (uint32_t i = 501; i <= 550; ++i) tenSeconds.append({i});
  auto missing = tenSeconds.page(true, 0);
  assert(missing.lost == 50 && missing.records[0].sampleNumber == 51);
}
