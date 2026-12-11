#pragma once

#include <audioapi/utils/Macros.h>
#include <audioapi/utils/concurrency/SpscChannel.hpp>
#include <concepts>
#include <cstdint>
#include <optional>
#include <thread>
#include <utility>

using namespace audioapi::channels::spsc;

namespace audioapi::task_offloader {

/// @brief What `TaskOffloader::shutdown` does with the worker thread once it has asked it to stop.
enum class ShutdownPolicy : std::uint8_t {
  /// Waits for the worker to run the queued tasks and stop.
  Join,
  /// Leaves the worker to run the queued tasks and stop on its own: for an owner that must
  /// not wait, such as a destructor running inside the garbage collector.
  Detach,
};

/// @brief A utility class to offload task to a separate thread using a SPSC channel.
/// @tparam T The type of data to be sent through the channel.
/// @tparam Strategy The overflow strategy for the SPSC channel.
/// @tparam Wait The wait strategy for the SPSC channel.
template <typename T, OverflowStrategy Strategy, WaitStrategy Wait>
class TaskOffloader {
  /// An empty message asks the worker thread to stop.
  using Message = std::optional<T>;

 public:
  /// @note A detached worker outlives the offloader: @p task must own what it uses.
  template <std::invocable<T> Func>
  explicit TaskOffloader(
      size_t capacity,
      Func &&task,
      ShutdownPolicy shutdownPolicy = ShutdownPolicy::Join)
      : shutdownPolicy_(shutdownPolicy) {
    auto [sender, receiver] = channels::spsc::channel<Message, Strategy, Wait>(capacity);
    sender_ = std::move(sender);

    // The worker owns its end of the channel, and nothing of the offloader: it can outlive it.
    workerThread_ =
        std::thread([receiver = std::move(receiver), task = std::forward<Func>(task)]() mutable {
          while (Message message = receiver.receive()) {
            task(std::move(*message));
          }
        });
  }

  // delete other functions
  DELETE_COPY_AND_MOVE(TaskOffloader);

  ~TaskOffloader() {
    shutdown();
  }

  /// @brief Hands @p value to the worker thread.
  /// @note One thread at a time: the channel has a single producer.
  void send(T &&value) {
    sender_.send(Message{std::move(value)});
  }

  /// @brief Asks the worker thread to stop once it has run the queued tasks, and waits for it
  /// unless the policy is `ShutdownPolicy::Detach`.
  void shutdown() {
    if (!workerThread_.joinable()) {
      return;
    }
    sender_.send(std::nullopt);
    if (shutdownPolicy_ == ShutdownPolicy::Detach) {
      workerThread_.detach();
    } else {
      workerThread_.join();
    }
  }

 private:
  Sender<Message, Strategy, Wait> sender_;
  std::thread workerThread_;
  ShutdownPolicy shutdownPolicy_;
};

} // namespace audioapi::task_offloader
