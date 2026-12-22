#include <audioapi/utils/BoundedPriorityQueue.hpp>
#include <gtest/gtest.h>

#include <cstdint>
#include <utility>
#include <vector>

namespace audioapi {

namespace {

struct Event {
  int64_t time;
  int id;
};

// Transparent comparator (heterogeneous key lookups), mirroring how the audio
// param queues use lowerBound/upperBound with a raw time key.
struct ByTime {
  using is_transparent = void;
  bool operator()(const Event &a, const Event &b) const {
    return a.time < b.time;
  }
  bool operator()(const Event &a, int64_t b) const {
    return a.time < b;
  }
  bool operator()(int64_t a, const Event &b) const {
    return a < b.time;
  }
};

} // namespace

TEST(BoundedPriorityQueueTest, KeepsAscendingOrderAndRespectsBounds) {
  BoundedPriorityQueue<Event, 8, ByTime> q;
  EXPECT_TRUE(q.isEmpty());

  // Insert with descending keys; the queue must keep them ascending.
  for (int i = 0; i < 8; ++i) {
    EXPECT_TRUE(q.push(Event{static_cast<int64_t>(100 - i * 10), i}));
  }
  EXPECT_TRUE(q.isFull());
  EXPECT_EQ(q.size(), 8u);
  EXPECT_FALSE(q.push(Event{5, 99})); // rejected when full
  EXPECT_EQ(q.size(), 8u);

  EXPECT_EQ(q.peekFront().time, 30); // 100 - 7*10
  EXPECT_EQ(q.peekBack().time, 100);

  int64_t prev = -1;
  for (auto it = q.begin(); it != q.end(); ++it) {
    EXPECT_LT(prev, it->time);
    prev = it->time;
  }
}

TEST(BoundedPriorityQueueTest, PopReturnsSmallestFirst) {
  BoundedPriorityQueue<Event, 4, ByTime> q;
  q.push(Event{30, 0});
  q.push(Event{10, 1});
  q.push(Event{20, 2});

  Event out{};
  EXPECT_TRUE(q.pop(out));
  EXPECT_EQ(out.time, 10);
  EXPECT_TRUE(q.pop(out));
  EXPECT_EQ(out.time, 20);
  EXPECT_TRUE(q.pop()); // drop 30 without retrieving
  EXPECT_TRUE(q.isEmpty());
  EXPECT_FALSE(q.pop(out)); // empty
}

TEST(BoundedPriorityQueueTest, RecyclesNodesUnderChurn) {
  // Far more insert/erase cycles than Capacity. If freed nodes were not
  // recycled the fixed pool would exhaust and allocate() would throw.
  BoundedPriorityQueue<Event, 8, ByTime> q;
  for (int i = 0; i < 6; ++i) {
    q.push(Event{.time = static_cast<int64_t>(i), .id = i});
  }
  int64_t key = 1000;
  for (int round = 0; round < 100000; ++round) {
    ASSERT_TRUE(q.push(Event{key++, round}));
    ASSERT_TRUE(q.pop());
  }
  EXPECT_EQ(q.size(), 6u);
}

TEST(BoundedPriorityQueueTest, BoundsExtractMutateAndReinsert) {
  BoundedPriorityQueue<Event, 8, ByTime> q;
  for (int i = 0; i < 5; ++i) {
    q.push(Event{.time = static_cast<int64_t>(i * 10), .id = i}); // 0,10,20,30,40
  }

  auto it = q.upperBound(static_cast<int64_t>(15)); // first key > 15 -> 20
  ASSERT_NE(it, q.end());
  EXPECT_EQ(it->time, 20);

  auto node = q.extract(it); // detach node holding 20
  node.value().time = 25;    // mutate key while detached (no reallocation)
  q.insert(q.upperBound(static_cast<int64_t>(25)), std::move(node));
  EXPECT_EQ(q.size(), 5u);

  std::vector<int64_t> times;
  for (auto i = q.begin(); i != q.end(); ++i) {
    times.push_back(i->time);
  }
  EXPECT_EQ(times, (std::vector<int64_t>{0, 10, 25, 30, 40}));

  // Range erase: drop everything >= 30.
  q.erase(q.lowerBound(static_cast<int64_t>(30)), q.end());
  EXPECT_EQ(q.size(), 3u);
  EXPECT_EQ(q.peekBack().time, 25);
}

// The queue's storage is sized from sizeof(T) plus a bound on the container's
// own per-node fields, so reaching capacity must never depend on the standard
// library's allocator internals -- an earlier std::pmr-backed implementation ran
// out of buffer on libstdc++ several elements short of capacity while passing on
// libc++.
template <typename T>
class BoundedPriorityQueueCapacityTest : public ::testing::Test {};

struct Tiny {
  int8_t key;
};
struct Medium {
  double key;
  uint64_t id;
};
struct Wide {
  int64_t key;
  char payload[200];
};
struct OverAligned {
  alignas(64) double key;
};

struct ByKey {
  template <typename T>
  bool operator()(const T &a, const T &b) const {
    return a.key < b.key;
  }
};

using ElementTypes = ::testing::Types<Tiny, Medium, Wide, OverAligned>;
TYPED_TEST_SUITE(BoundedPriorityQueueCapacityTest, ElementTypes);

TYPED_TEST(BoundedPriorityQueueCapacityTest, AcceptsExactlyCapacityElements) {
  constexpr size_t capacity = 64;
  BoundedPriorityQueue<TypeParam, capacity, ByKey> q;

  for (size_t i = 0; i < capacity; ++i) {
    TypeParam element{};
    element.key = static_cast<decltype(element.key)>(i);
    ASSERT_TRUE(q.push(element)) << "rejected element " << i << " of " << capacity;
  }

  EXPECT_TRUE(q.isFull());
  EXPECT_EQ(q.size(), capacity);

  TypeParam extra{};
  extra.key = 0;
  EXPECT_FALSE(q.push(extra));
  EXPECT_EQ(q.size(), capacity);
}

} // namespace audioapi
