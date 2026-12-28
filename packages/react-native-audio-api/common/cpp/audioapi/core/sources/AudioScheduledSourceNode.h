#pragma once

#include <audioapi/core/AudioNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/events/EventCaller.hpp>

#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace audioapi {

class BaseAudioContext;

class AudioScheduledSourceNode : public AudioNode {
 public:
  // UNSCHEDULED: The node is not scheduled to play.
  // SCHEDULED: The node is scheduled to play at a specific time.
  // PLAYING: The node is currently playing.
  // PAUSED: The node renders silence and keeps its position until resumed. Its stop time
  //         still applies: a node that is still paused at that time finishes without playing again.
  // STOP_SCHEDULED: The node is scheduled to stop at a specific time, but is still playing.
  // FINISHED: The node has finished playing.
  enum class PlaybackState : std::uint8_t {
    UNSCHEDULED,
    SCHEDULED,
    PLAYING,
    PAUSED,
    STOP_SCHEDULED,
    FINISHED
  };
  explicit AudioScheduledSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const AudioScheduledSourceNodeOptions &options = AudioScheduledSourceNodeOptions());

  virtual void start(double when);
  /// @brief Sets the time the node finishes at; until it has finished, a later call replaces
  /// that time. A stop time at or before the start time means the node never plays and ends
  /// once the clock reaches the stop time.
  /// @note Audio Thread only
  virtual void stop(double when);

  /// @brief Suspends a scheduled or playing node; any other state is left alone.
  /// @note Audio Thread only
  virtual void pause();

  /// @brief Schedules a paused node to continue at `when`, keeping its stop time.
  /// @param currentTime The context's time when the call is applied.
  /// @note Audio Thread only
  void resume(double when, double currentTime);

  /// @note Audio Thread only
  bool isUnscheduled() const;

  /// @note Audio Thread only
  bool isScheduled() const;

  /// @note Audio Thread only
  bool isPlaying() const;

  /// @note Audio Thread only
  bool isPaused() const;

  /// @note Audio Thread only
  bool isFinished() const;

  /// @note Audio Thread only
  bool isStopScheduled() const;

  /// @brief Whether the node has finished for good. Unlike playbackState_, safe
  /// to read from any thread; set before `ended` is dispatched.
  [[nodiscard]] bool hasEnded() const;

  void disable() override;

  /// @brief Finishes the node (one-shot `ended`, then disable) once its stop time lies
  /// entirely before the quantum that is about to render, mirroring the "first silent
  /// quantum" branch of the render path. A source nobody pulls never renders, so without
  /// this a stopped-then-disconnected source would stay PLAYING, never fire `ended` and
  /// never satisfy canBeDestructed().
  /// @note Audio Thread only
  void advanceWithoutRender(const RenderQuantum &quantum) override;

  void assignOnEndedCallbackId(uint64_t callbackId);

  bool canBeDestructed() const override;

  [[nodiscard]] std::optional<size_t> getOutputChannelNumber() const override;

  /// @brief Null while the node skips rendering, so that no other node mixes its silence.
  /// @note Audio Thread only
  [[nodiscard]] const DSPAudioBuffer *getOutput() const override;

 protected:
  std::optional<double> startTime_;
  std::optional<double> stopTime_;

  PlaybackState playbackState_;

  /// @brief Runs the node's params in a quantum before its start time, when nothing else needs to.
  /// @return false if the node has to render that quantum anyway.
  /// @note Audio Thread only
  virtual bool runParamsBeforeStart(const RenderQuantum & /*quantum*/) {
    return false;
  }

  void processInputs(
      const RenderQuantum &quantum,
      const std::vector<const DSPAudioBuffer *> &inputs) override;

  /// @note Audio Thread only
  void markEnded();

  /// @param firstFrame Position on the context clock of the first of the `framesToProcess`
  /// frames, `RenderQuantum::startFrame` of the quantum being rendered.
  void updatePlaybackInfo(
      size_t firstFrame,
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
      int framesToProcess,
      size_t &startOffset,
      size_t &nonSilentFramesToProcess);

  void handleStopScheduled();

 private:
  EventCaller<AudioEvent::ENDED> onEndedEvent_;
  std::atomic<bool> hasEnded_{false};
  bool skipsRendering_ = false;

  void finishIfStopFrameReached(size_t stopFrame, size_t lastFrame);
};

} // namespace audioapi
