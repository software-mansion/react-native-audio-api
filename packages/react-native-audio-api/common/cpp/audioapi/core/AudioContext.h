#pragma once

#include <audioapi/core/AudioPlayer.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/types/AudioContextLatencyHint.h>
#include <audioapi/core/types/AudioContextOptions.h>
#include <audioapi/core/types/AudioTimestamp.h>
#include <audioapi/core/utils/AudioThreadGate.h>
#include <audioapi/core/utils/StreamFailureReporter.h>
#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/EventCaller.hpp>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/Macros.h>
#include <audioapi/utils/Result.hpp>

#include <memory>
#include <string>

namespace audioapi {

class AudioContext : public BaseAudioContext {
 public:
  explicit AudioContext(
      float sampleRate,
      AndroidOutputProfile androidOutputProfile,
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry,
      AudioContextLatencyHint latencyHint);
  ~AudioContext() override;
  DELETE_COPY_AND_MOVE(AudioContext);

  /// @brief Lifecycle transitions. They change only the engine's state: settling the JS promise,
  /// which publishes the new state to JS, is up to the caller.
  /// @note Run them through `runLifecycleOperation()`: the caller must hold `driverMutex_`.
  [[nodiscard]] Result<NoneType, std::string> close();
  [[nodiscard]] Result<NoneType, std::string> resume();
  [[nodiscard]] Result<NoneType, std::string> suspend();

  /// @brief Returns the base latency of the audio context in seconds.
  /// @returns The base latency in seconds.
  [[nodiscard]] double getBaseLatency() const;

  /// @brief Returns the output latency of the audio context in seconds.
  /// @returns The output latency in seconds.
  [[nodiscard]] double getOutputLatency() const;

  /// @brief Spec `getOutputTimestamp()`: the context time of the sample leaving the output device
  /// now, and now on the `performance.now()` clock. Both are zero before the first rendered block
  /// or where the platform cannot tell.
  /// @note JS Thread only.
  [[nodiscard]] AudioTimestamp getOutputTimestamp() const;

  void assignOnErrorCallbackId(uint64_t callbackId);

 private:
  AudioContextLatencyHint latencyHint_;
  AndroidOutputProfile androidOutputProfile_;
  /// Armed while the player may render the graph. Shared with the player, whose platform callbacks
  /// can outlive both.
  const std::shared_ptr<AudioThreadGate> renderGate_ = std::make_shared<AudioThreadGate>();
  const std::shared_ptr<StreamFailureReporter> streamFailures_;
  std::shared_ptr<AudioPlayer> audioPlayer_;

  EventCaller<AudioEvent::CONTEXT_ERROR> onErrorEvent_;

  /// Hands the graph to the audio thread and starts the stream, or takes the graph back when that
  /// fails. Caller must hold `driverMutex_`.
  bool startRendering();

  /// Stops the stream and takes the graph back. Caller must hold `driverMutex_`.
  void stopRendering();

  /// Waits out the last render and makes the graph's producer drain its own channels again, so
  /// changes made while nothing renders cannot fill them and block. Call with `renderGate_`
  /// disarmed. Caller must hold `driverMutex_`.
  void takeGraphBack();

  /// Runs on the platform thread that saw the stream die.
  void onStreamFailure(const StreamFailureReporter::IsStillFailed &isStillFailed);
};

} // namespace audioapi
