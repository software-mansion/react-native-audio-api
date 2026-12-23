#pragma once

#include <audioapi/utils/Macros.h>
#include <audioapi/utils/concurrency/ITaskExecutor.h>
#include <audioapi/utils/concurrency/TaskOffloader.hpp>

#include <cstddef>
#include <functional>
#include <utility>

namespace audioapi {

/// @brief One worker thread fed by an SPSC queue: tasks run strictly in scheduling order.
/// Use it where later calls must observe the effect of earlier ones, e.g. a recorder's
/// start / stop / pause lane. The destructor drains queued tasks before joining the worker, or
/// leaves them to a detached worker with `ShutdownPolicy::Detach`.
class SerialTaskExecutor : public ITaskExecutor {
  using Offloader = TaskOffloader<
      std::function<void()>,
      spsc::OverflowStrategy::WAIT_ON_FULL,
      spsc::WaitStrategy::ATOMIC_WAIT>;

 public:
  static constexpr size_t DEFAULT_CAPACITY = 32;

  explicit SerialTaskExecutor(
      size_t capacity = DEFAULT_CAPACITY,
      ShutdownPolicy shutdownPolicy = ShutdownPolicy::Join)
      : offloader_(capacity, [](std::function<void()> &&task) { task(); }, shutdownPolicy) {}
  DELETE_COPY_AND_MOVE(SerialTaskExecutor);
  ~SerialTaskExecutor() override = default;

  void schedule(std::function<void()> &&task) override {
    offloader_.send(std::move(task));
  }

 private:
  Offloader offloader_;
};

} // namespace audioapi
