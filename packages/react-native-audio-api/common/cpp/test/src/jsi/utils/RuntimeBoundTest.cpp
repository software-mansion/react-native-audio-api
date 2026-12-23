#include <audioapi/jsi/utils/RuntimeBound.h>
#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace audioapi {

namespace {

/// Stands in for a JS value: a jsi handle with no runtime behind it that counts its releases, so a
/// test can tell when, and how often, the value that a runtime lent to C++ is destroyed.
class CountedValue : public facebook::jsi::Pointer {
 public:
  explicit CountedValue(std::atomic<int> &destroyed) : Pointer(new CountedRelease(destroyed)) {}

 private:
  class CountedRelease final : public facebook::jsi::Runtime::PointerValue {
   public:
    explicit CountedRelease(std::atomic<int> &destroyed) : destroyed_(&destroyed) {}

    void invalidate() noexcept override {
      destroyed_->fetch_add(1);
      delete this;
    }

   private:
    std::atomic<int> *destroyed_;
  };
};

} // namespace

static_assert(detail::RuntimeBindable<facebook::jsi::Function>);
static_assert(detail::RuntimeBindable<facebook::jsi::Value>);
static_assert(!detail::RuntimeBindable<std::shared_ptr<facebook::jsi::Function>>);
static_assert(!detail::RuntimeBindable<std::shared_ptr<CountedValue>>);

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
  threads.reserve(handlesPerThread.size());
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

} // namespace audioapi
