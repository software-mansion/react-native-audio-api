#pragma once

#include <audioapi/utils/Macros.h>

#include <functional>
#include <mutex>
#include <utility>

namespace audioapi {

/// @brief Carries a stream failure from a platform thread to the player's owner, which that thread
/// may outlive. Shared by both, so neither has to keep the other alive: the owner disconnects when
/// it dies, and a later report does nothing.
class StreamFailureReporter {
 public:
  /// Tells whether the stream still needs the owner's help. May first try to recover it.
  using IsStillFailed = std::function<bool()>;

  explicit StreamFailureReporter(std::function<void(const IsStillFailed &)> handler)
      : handler_(std::move(handler)) {}
  DELETE_COPY_AND_MOVE(StreamFailureReporter);
  ~StreamFailureReporter() = default;

  /// @brief Runs the handler, unless the owner is gone. The owner, and the player it owns, stay
  /// alive until this returns, so @p isStillFailed may use a raw player pointer.
  /// @note Any thread but the audio thread.
  void report(const IsStillFailed &isStillFailed) {
    std::scoped_lock lock(mutex_);
    if (handler_) {
      handler_(isStillFailed);
    }
  }

  /// @brief Drops the handler, after waiting for a report in progress.
  /// @note The owner's destructor only, before it takes any lock the handler takes.
  void disconnect() {
    std::scoped_lock lock(mutex_);
    handler_ = nullptr;
  }

 private:
  std::mutex mutex_;
  std::function<void(const IsStillFailed &)> handler_;
};

} // namespace audioapi
