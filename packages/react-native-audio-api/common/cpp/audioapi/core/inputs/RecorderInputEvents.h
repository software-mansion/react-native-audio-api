#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace audioapi {

class AudioRecorder;

/// Prefixes a platform's reason when it gives up recovering the input.
inline constexpr std::string_view kInputRecoveryFailed = "Recorder input could not be recovered: ";

/// @brief What an open input reports to the recorder that opened it, from the input's own threads.
// Events from an input that has been closed since, or whose recorder is gone, are dropped,
// so a late platform notification cannot reach another session.
class RecorderInputEvents {
 public:
  /// The platform reconfigured the open input on its own (an iOS route change).
  void formatChanged() const;
  /// The capture stream died and has to be reopened (an Android disconnect).
  void lost() const;
  /// Something about the input the app should know, such as a recovery that failed; reported
  /// through onError as it is. The session goes on.
  void error(const std::string &message) const;

  /// The recording session that opened the input. Unique per session and kept across reroutes.
  [[nodiscard]] uint64_t sessionId() const {
    return sessionId_;
  }

 private:
  friend class AudioRecorder;

  RecorderInputEvents(
      std::weak_ptr<AudioRecorder> recorder,
      uint64_t sessionId,
      uint64_t openedGeneration)
      : recorder_(std::move(recorder)),
        sessionId_(sessionId),
        openedGeneration_(openedGeneration) {}

  std::weak_ptr<AudioRecorder> recorder_;
  uint64_t sessionId_;
  /// AudioRecorder's input generation when the input was opened.
  uint64_t openedGeneration_;
};

} // namespace audioapi
