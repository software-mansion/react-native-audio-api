#pragma once

#import <AVFoundation/AVFoundation.h>
#import <audioapi/ios/system/AudioEngine.h>

#include <audioapi/core/AudioPlayer.hpp>
#include <audioapi/core/types/AudioContextLatencyHint.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/Macros.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace audioapi {

class IOSAudioPlayer : public AudioPlayer {
 public:
  IOSAudioPlayer(
      const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
      float sampleRate,
      const std::shared_ptr<AudioThreadGate> &renderGate,
      const std::shared_ptr<StreamFailureReporter> &streamFailures,
      AudioContextLatencyHint latencyHint);
  ~IOSAudioPlayer() override;

  DELETE_COPY_AND_MOVE(IOSAudioPlayer);

  bool start() override;
  void stop() override;
  void cleanup() override;

  [[nodiscard]] bool isRunning() const override;

  [[nodiscard]] double getBaseLatency() const override;
  [[nodiscard]] double getOutputLatency() const override;

  /// The host time CoreAudio attaches to a buffer is when its first frame leaves the I/O
  /// unit; the session's `outputLatency` covers the rest of the way to the speaker.
  [[nodiscard]] std::optional<OutputPresentation> getOutputPresentation() override;

  /// Mach uptime: the clock React Native's `performance.now()` reads on iOS, and the one
  /// CoreAudio stamps buffers with. libc++ `steady_clock` (`CLOCK_MONOTONIC_RAW`) keeps counting
  /// while the device sleeps, so it runs ahead of both by the total sleep since boot.
  [[nodiscard]] std::int64_t presentationClockNowNs() const override;

 private:
  /// @note Audio Thread only.
  void
  deliverOutputBuffers(AudioBufferList *outputData, int numFrames, const AudioTimeStamp *timestamp);

  /// In frames of the session's own rate, which may differ from the context's.
  int preferredIOBufferFrames_;
  AVAudioSourceNodeRenderBlock renderBlock_;
  /// The attached source node's id; nil while detached.
  NSString *sourceNodeId_;
};

} // namespace audioapi
