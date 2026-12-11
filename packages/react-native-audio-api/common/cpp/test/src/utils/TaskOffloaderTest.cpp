#include <audioapi/utils/concurrency/SpscChannel.hpp>
#include <audioapi/utils/concurrency/TaskOffloader.hpp>
#include <gtest/gtest.h>
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

namespace audioapi::test {

struct TestWriterData {
  int numFrames = 0;
};

TEST(TaskOffloaderTest, ShutdownDrainsQueuedTasks) {
  std::atomic<int> processedCount{0};
  std::vector<int> processedFrames;
  processedFrames.reserve(8);

  task_offloader::TaskOffloader<
      TestWriterData,
      channels::spsc::OverflowStrategy::WAIT_ON_FULL,
      channels::spsc::WaitStrategy::YIELD>
      offloader(8, [&](TestWriterData data) {
        processedFrames.push_back(data.numFrames);
        processedCount.fetch_add(1, std::memory_order_relaxed);
      });

  for (int i = 0; i < 5; ++i) {
    offloader.send(TestWriterData{.numFrames = i + 1});
  }

  offloader.shutdown();

  EXPECT_EQ(processedCount.load(), 5);
  ASSERT_EQ(processedFrames.size(), 5U);
  for (int i = 0; i < 5; ++i) {
    EXPECT_EQ(processedFrames[static_cast<size_t>(i)], i + 1);
  }
}

TEST(TaskOffloaderTest, DestructorDrainsQueuedTasks) {
  std::atomic<int> processedCount{0};

  {
    auto offloader = std::make_unique<task_offloader::TaskOffloader<
        TestWriterData,
        channels::spsc::OverflowStrategy::WAIT_ON_FULL,
        channels::spsc::WaitStrategy::YIELD>>(4, [&](TestWriterData data) {
      processedCount.fetch_add(1, std::memory_order_relaxed);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    });

    for (int i = 0; i < 3; ++i) {
      offloader->send(TestWriterData{.numFrames = 128});
    }
  }

  EXPECT_EQ(processedCount.load(), 3);
}

TEST(TaskOffloaderTest, DetachedWorkerRunsQueuedTasksAfterTheOffloaderIsGone) {
  // Owned by the task: a detached worker outlives the offloader, and here the test body.
  auto processedCount = std::make_shared<std::atomic<int>>(0);
  auto mayRun = std::make_shared<std::atomic<bool>>(false);

  {
    task_offloader::TaskOffloader<
        TestWriterData,
        channels::spsc::OverflowStrategy::WAIT_ON_FULL,
        channels::spsc::WaitStrategy::YIELD>
        offloader(
            4,
            [processedCount, mayRun](TestWriterData data) {
              while (!mayRun->load(std::memory_order_acquire)) {
                std::this_thread::yield();
              }
              processedCount->fetch_add(1, std::memory_order_relaxed);
            },
            task_offloader::ShutdownPolicy::Detach);

    for (int i = 0; i < 3; ++i) {
      offloader.send(TestWriterData{.numFrames = 128});
    }
  }

  // The destructor returned while every task was still held back: it did not wait for them.
  EXPECT_EQ(processedCount->load(std::memory_order_relaxed), 0);

  mayRun->store(true, std::memory_order_release);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (processedCount->load(std::memory_order_relaxed) < 3 &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  EXPECT_EQ(processedCount->load(std::memory_order_relaxed), 3);
}

} // namespace audioapi::test
