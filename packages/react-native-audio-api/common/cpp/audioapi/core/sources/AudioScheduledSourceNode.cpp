#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/EventDispatcher.h>
#if !RN_AUDIO_API_TEST
#include <audioapi/core/AudioContext.h>
#endif // RN_AUDIO_API_TEST

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace audioapi {

AudioScheduledSourceNode::AudioScheduledSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const AudioScheduledSourceNodeOptions &options)
    : AudioNode(context->getSampleRate(), options),
      playbackState_(PlaybackState::UNSCHEDULED),
      onEndedEvent_(context->getEventDispatcher(), context->getAudioEventProducer()) {}

void AudioScheduledSourceNode::start(double when) {
  playbackState_ = PlaybackState::SCHEDULED;
  startTime_ = when;
}

void AudioScheduledSourceNode::stop(double when) {
  if (isFinished()) {
    return;
  }

  stopTime_ = when;
}

void AudioScheduledSourceNode::pause() {
  if (isScheduled() || isPlaying()) {
    playbackState_ = PlaybackState::PAUSED;
  }
}

void AudioScheduledSourceNode::resume(double when, double currentTime) {
  if (!isPaused()) {
    return;
  }

  if (stopTime_) {
    const auto resumeTime = std::max(when, currentTime);
    if (*stopTime_ <= resumeTime) {
      return;
    }
  }

  // Not through the virtual start(): an override may treat it as a fresh start
  // and drop the stop time.
  playbackState_ = PlaybackState::SCHEDULED;
  startTime_ = when;
}

bool AudioScheduledSourceNode::isUnscheduled() const {
  return playbackState_ == PlaybackState::UNSCHEDULED;
}

bool AudioScheduledSourceNode::isScheduled() const {
  return playbackState_ == PlaybackState::SCHEDULED;
}

bool AudioScheduledSourceNode::isPlaying() const {
  return playbackState_ == PlaybackState::PLAYING;
}

bool AudioScheduledSourceNode::isPaused() const {
  return playbackState_ == PlaybackState::PAUSED;
}

bool AudioScheduledSourceNode::isFinished() const {
  return playbackState_ == PlaybackState::FINISHED;
}

bool AudioScheduledSourceNode::isStopScheduled() const {
  return playbackState_ == PlaybackState::STOP_SCHEDULED;
}

bool AudioScheduledSourceNode::hasEnded() const {
  return hasEnded_.load(std::memory_order_acquire);
}

void AudioScheduledSourceNode::markEnded() {
  hasEnded_.store(true, std::memory_order_release);
}

bool AudioScheduledSourceNode::canBeDestructed() const {
  // A paused node can only be resumed through its JS handle, so once nothing
  // holds it, it will never play again.
  return isUnscheduled() || isPaused() || isFinished();
}

std::optional<size_t> AudioScheduledSourceNode::getOutputChannelNumber() const {
  return outputChannelNumber_.load(std::memory_order_acquire);
}

const DSPAudioBuffer *AudioScheduledSourceNode::getOutput() const {
  return skipsRendering_ ? nullptr : AudioNode::getOutput();
}

void AudioScheduledSourceNode::processInputs(
    const RenderQuantum &quantum,
    const std::vector<const DSPAudioBuffer *> &inputs) {
  const size_t endFrame = quantum.startFrame + static_cast<size_t>(quantum.frames);
  const auto isBeforeQuantumEnd = [&](const std::optional<double> &time) {
    return time && dsp::timeToSampleFrame(*time, getSampleRate()) < endFrame;
  };
  skipsRendering_ = isScheduled() && !isBeforeQuantumEnd(startTime_) &&
      !isBeforeQuantumEnd(stopTime_) && runParamsBeforeStart(quantum);
  if (!skipsRendering_) {
    AudioNode::processInputs(quantum, inputs);
  }
}

void AudioScheduledSourceNode::updatePlaybackInfo(
    size_t firstFrame,
    const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
    int framesToProcess,
    size_t &startOffset,
    size_t &nonSilentFramesToProcess) {
  const float sampleRate = getSampleRate();
  size_t lastFrame = firstFrame + framesToProcess - 1;
  const size_t scheduledStartFrame =
      startTime_ ? dsp::timeToSampleFrame(*startTime_, sampleRate) : firstFrame;
  size_t startFrame = std::max(scheduledStartFrame, firstFrame);
  size_t stopFrame = stopTime_ ? dsp::timeToSampleFrame(*stopTime_, sampleRate)
                               : std::numeric_limits<size_t>::max();
  if (isFinished()) {
    startOffset = 0;
    nonSilentFramesToProcess = 0;
    return;
  }

  if (isPaused()) {
    startOffset = 0;
    nonSilentFramesToProcess = 0;
    finishIfStopFrameReached(stopFrame, lastFrame);
    return;
  }

  if (isScheduled()) {
    // stop() at or before the start time: the node never plays
    if (stopFrame <= scheduledStartFrame) {
      startOffset = 0;
      nonSilentFramesToProcess = 0;
      finishIfStopFrameReached(stopFrame, lastFrame);
      return;
    }

    // not yet playing
    if (startFrame > lastFrame) {
      startOffset = 0;
      nonSilentFramesToProcess = 0;
      return;
    }

    // start playing
    // zero first frames before starting frame
    playbackState_ = PlaybackState::PLAYING;
    startOffset = std::max(startFrame, firstFrame) - firstFrame > 0
        ? std::max(startFrame, firstFrame) - firstFrame
        : 0;
    nonSilentFramesToProcess =
        std::max(std::min(lastFrame + 1, stopFrame), startFrame) - startFrame;

    assert(startOffset <= framesToProcess);
    assert(nonSilentFramesToProcess <= framesToProcess);

    // stop will happen in the same render quantum
    if (stopFrame <= lastFrame && stopFrame >= firstFrame) {
      playbackState_ = PlaybackState::STOP_SCHEDULED;
      processingBuffer->zero(stopFrame - firstFrame, lastFrame + 1 - stopFrame);
    }

    processingBuffer->zero(0, startOffset);
    return;
  }

  // the node is playing

  // stop will happen in this render quantum
  // zero remaining frames after stop frame
  if (stopFrame <= lastFrame && stopFrame >= firstFrame) {
    playbackState_ = PlaybackState::STOP_SCHEDULED;
    startOffset = 0;
    nonSilentFramesToProcess = stopFrame - firstFrame;

    assert(startOffset <= framesToProcess);
    assert(nonSilentFramesToProcess <= framesToProcess);

    processingBuffer->zero(stopFrame - firstFrame, lastFrame + 1 - stopFrame);
    return;
  }

  // mark as finished in first silent render quantum
  if (stopFrame < firstFrame) {
    startOffset = 0;
    nonSilentFramesToProcess = 0;

    playbackState_ = PlaybackState::STOP_SCHEDULED;
    handleStopScheduled();
    return;
  }

  if (isUnscheduled()) {
    startOffset = 0;
    nonSilentFramesToProcess = 0;
    return;
  }

  // normal "mid-buffer" playback
  startOffset = 0;
  nonSilentFramesToProcess = framesToProcess;
}

void AudioScheduledSourceNode::disable() {
  markEnded();
  onEndedEvent_.dispatchEmptyFromAudioThread();
  AudioNode::disable();
}

void AudioScheduledSourceNode::advanceWithoutRender(const RenderQuantum &quantum) {
  if (isUnscheduled() || isFinished() || !stopTime_) {
    return;
  }

  const auto stopFrame = dsp::timeToSampleFrame(*stopTime_, getSampleRate());
  if (stopFrame >= quantum.startFrame) {
    return;
  }

  playbackState_ = PlaybackState::STOP_SCHEDULED;
  handleStopScheduled();
}

void AudioScheduledSourceNode::assignOnEndedCallbackId(uint64_t callbackId) {
  onEndedEvent_.assignCallbackId(callbackId);
}

void AudioScheduledSourceNode::finishIfStopFrameReached(size_t stopFrame, size_t lastFrame) {
  if (stopFrame <= lastFrame) {
    playbackState_ = PlaybackState::STOP_SCHEDULED;
    handleStopScheduled();
  }
}

void AudioScheduledSourceNode::handleStopScheduled() {
  if (isStopScheduled()) {
    playbackState_ = PlaybackState::FINISHED;
    disable();
  }
}

} // namespace audioapi
