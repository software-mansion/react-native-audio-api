#pragma once

#include <audioapi/utils/Macros.h>
#include <oboe/Oboe.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>

#include <audioapi/core/AudioPlayer.hpp>
#include <audioapi/core/types/AudioContextOptions.h>

namespace audioapi {

using namespace oboe;

class AndroidAudioPlayer : public AudioPlayer,
                           public AudioStreamDataCallback,
                           public AudioStreamErrorCallback,
                           public std::enable_shared_from_this<AndroidAudioPlayer> {
 public:
  AndroidAudioPlayer(
      const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
      float sampleRate,
      const std::shared_ptr<AudioThreadGate> &renderGate,
      AudioContextLatencyHint latencyHint,
      AndroidOutputProfile outputProfile);
  DELETE_COPY_AND_MOVE(AndroidAudioPlayer);
  ~AndroidAudioPlayer() override = default;

  bool start(std::function<void()> onStreamFailure) override;
  void stop() override;
  void cleanup() override;

  /// Replaces the current stream if it has died because the device went away.
  bool tryRecoverStream() override;

  [[nodiscard]] bool isRunning() const override;

  [[nodiscard]] double getBaseLatency() const override;
  [[nodiscard]] double getOutputLatency() const override;

  /// Maps the stream position Oboe reports as presented (`getTimestamp`) onto context frames.
  /// Without a device timestamp (OpenSL ES, or right after start) it assumes the last callback's
  /// first frame plays one output latency after that callback ran.
  [[nodiscard]] std::optional<OutputPresentation> getOutputPresentation() override;

  DataCallbackResult onAudioReady(AudioStream *oboeStream, void *audioData, int32_t numFrames)
      override;

  void onErrorAfterClose(AudioStream *audioStream, Result error) override;

 private:
  std::shared_ptr<AudioStream> mStream_;
  /// `Locked` methods require it to be held by the caller and must not call the public locking methods.
  /// The context calls in with its driver mutex held, so that one always comes first.
  mutable std::mutex streamMutex_;
  /// Set by the first `start()`, before any stream exists, and never changed again. So Oboe's error
  /// thread reads it without `streamMutex_`, which must not be held during the call.
  std::function<void()> onStreamFailure_;
  /// Updated on the audio thread from each Oboe callback `numFrames`.
  std::atomic<int32_t> lastCallbackFrameCount_{0};
  AndroidOutputProfile outputProfile_;
  /// Audio thread only. Counts down to the next check that the callback thread is still pinned.
  uint32_t callbacksUntilAffinityCheck_{0};
  /// `steady_clock` time of the last `startStreamLocked`; guarded by `streamMutex_`.
  std::int64_t streamStartedAtNs_ = 0;
  /// Stream position of the next frame `onAudioReady` renders. On API 30 and lower Oboe splits
  /// one device write into several fixed-size callbacks, which all see the same
  /// `getFramesWritten()`. Audio Thread only.
  std::int64_t streamFramesDelivered_ = 0;
  /// `getFramesWritten()` seen by the previous callback; a change marks a new device write.
  /// Audio Thread only.
  std::int64_t lastFramesWritten_ = -1;

  bool openAudioStreamLocked();
  bool rebuildStreamLocked();
  bool startStreamLocked();
  void cleanupLocked();
  [[nodiscard]] bool isRunningLocked() const;
  /// The last callback's size, or the device's burst size before the first callback.
  [[nodiscard]] double getBaseLatencyLocked() const;
  [[nodiscard]] double getOutputLatencyLocked() const;

  /// Pins the audio thread to the core it runs on
  void keepAudioThreadOnOneCore();
};

} // namespace audioapi
