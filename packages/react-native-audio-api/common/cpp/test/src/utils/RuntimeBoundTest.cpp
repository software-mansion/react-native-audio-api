#include <audioapi/jsi/RuntimeBound.h>
#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

using namespace audioapi;

namespace {

/// Stands in for a JS value: counts its destructions, so a test can tell when, and how often, the
/// value that a runtime lent to C++ is destroyed.
class CountedValue {
 public:
  explicit CountedValue(std::atomic<int> &destroyed) : destroyed_(&destroyed) {}
  CountedValue(CountedValue &&other) noexcept
      : destroyed_(std::exchange(other.destroyed_, nullptr)) {}
  CountedValue &operator=(CountedValue &&) = delete;
  CountedValue(const CountedValue &) = delete;
  CountedValue &operator=(const CountedValue &) = delete;
  ~CountedValue() {
    if (destroyed_ != nullptr) {
      destroyed_->fetch_add(1);
    }
  }

 private:
  std::atomic<int> *destroyed_;
};

} // namespace

TEST(RuntimeBoundTest, ValueLivesUntilItsLastHandleIsGone) {
  auto store = std::make_shared<detail::RuntimeBoundStore>();
  std::atomic<int> destroyed{0};
  std::optional<RuntimeBound<CountedValue>> first(std::in_place, store, CountedValue(destroyed));
  std::optional<RuntimeBound<CountedValue>> copy = first;

  first.reset();
  EXPECT_EQ(destroyed.load(), 0);
  EXPECT_NE(copy->get(), nullptr);

  copy.reset();
  EXPECT_EQ(destroyed.load(), 1);
}

// A runtime's teardown destroys what it lent while it still exists; handles kept by tasks that
// never ran are destroyed later, on any thread, and must not destroy the value again.
TEST(RuntimeBoundTest, TeardownDestroysEveryValueOnceAndEmptiesItsHandles) {
  auto store = std::make_shared<detail::RuntimeBoundStore>();
  std::atomic<int> destroyed{0};
  std::optional<RuntimeBound<CountedValue>> handle(std::in_place, store, CountedValue(destroyed));

  store->releaseAll();
  EXPECT_EQ(destroyed.load(), 1);
  EXPECT_EQ(handle->get(), nullptr);

  std::thread([moved = std::move(handle)]() mutable { moved.reset(); }).join();
  EXPECT_EQ(destroyed.load(), 1);
}

// Handles dropped on other threads while the runtime tears down: every value is destroyed exactly
// once, whichever side gets to it. Run under --tsan.
TEST(RuntimeBoundTest, HandlesDroppedDuringTeardownDestroyEachValueOnce) {
  constexpr int kHandles = 2000;
  constexpr int kDroppingThreads = 4;
  auto store = std::make_shared<detail::RuntimeBoundStore>();
  std::atomic<int> destroyed{0};
  std::vector<std::vector<RuntimeBound<CountedValue>>> handlesPerThread(kDroppingThreads);
  for (int i = 0; i < kHandles; ++i) {
    handlesPerThread[i % kDroppingThreads].emplace_back(store, CountedValue(destroyed));
  }

  std::atomic<bool> go{false};
  std::vector<std::thread> threads;
  for (auto &handles : handlesPerThread) {
    threads.emplace_back([&go, owned = std::move(handles)]() mutable {
      while (!go.load()) {}
      while (!owned.empty()) {
        owned.pop_back();
      }
    });
  }
  go.store(true);
  store->releaseAll();
  for (auto &thread : threads) {
    thread.join();
  }

  EXPECT_EQ(destroyed.load(), kHandles);
}
