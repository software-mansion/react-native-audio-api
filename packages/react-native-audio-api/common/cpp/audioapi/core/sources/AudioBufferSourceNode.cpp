#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/sources/AudioBufferSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/Wsola.h>
#include <audioapi/events/EventDispatcher.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

namespace audioapi {

AudioBufferSourceNode::AudioBufferSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const AudioBufferSourceOptions &options)
    : AudioScheduledSourceNode(context, options),
      pitchCorrection_(options.pitchCorrection),
      bufferProcessor_(context->getSampleRate()),
      detuneParam_(
          std::make_shared<AudioParam>(
              BaseAudioBufferSourceOptions::kDefaultDetune,
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context->getSampleRate(),
              options.detune)),
      playbackRateParam_(
          std::make_shared<AudioParam>(
              BaseAudioBufferSourceOptions::kDefaultPlaybackRate,
              options.pitchCorrection ? 0.0f : MOST_NEGATIVE_SINGLE_FLOAT,
              options.pitchCorrection ? dsp::Wsola::MAX_PLAYBACK_RATE : MOST_POSITIVE_SINGLE_FLOAT,
              context->getSampleRate(),
              options.playbackRate)),
      computedPlaybackRateParam_(
          std::make_shared<CompositeAudioParam<applyDetune>>(
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context->getSampleRate(),
              playbackRateParam_,
              detuneParam_)),
      positionChanged_(
          context->getEventDispatcher(),
          context->getAudioEventProducer(),
          static_cast<int>(context->getSampleRate())),
      onLoopEndedEvent_(context->getEventDispatcher(), context->getAudioEventProducer()) {
  setOnPositionChangedInterval(options.onpositionchangedInterval);
  bufferProcessor_.setLoop(options.loop);
  bufferProcessor_.setLoopStart(options.loopStart);
  bufferProcessor_.setLoopEnd(options.loopEnd);
}

void AudioBufferSourceNode::enablePitchCorrection(size_t channelCount) {
  bufferProcessor_.enablePitchCorrection(channelCount);
}

std::shared_ptr<AudioParam> AudioBufferSourceNode::getDetuneParam() const {
  return detuneParam_;
}

std::shared_ptr<AudioParam> AudioBufferSourceNode::getPlaybackRateParam() const {
  return playbackRateParam_;
}

void AudioBufferSourceNode::setLoop(bool loop) {
  bufferProcessor_.setLoop(loop);
}

void AudioBufferSourceNode::setLoopStart(double loopStart) {
  bufferProcessor_.setLoopStart(loopStart);
}

void AudioBufferSourceNode::setLoopEnd(double loopEnd) {
  bufferProcessor_.setLoopEnd(loopEnd);
}

void AudioBufferSourceNode::setBuffer(
    const std::shared_ptr<AudioBuffer> &buffer,
    const std::shared_ptr<DSPAudioBuffer> &audioBuffer,
    Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  if (isFinished()) {
    return;
  }

  if (auto replacedBuffer = bufferProcessor_.exchangeBuffer(buffer)) {
    disposer.dispose(std::move(replacedBuffer));
  }

  if (audioBuffer_ != nullptr) {
    disposer.dispose(std::move(audioBuffer_));
  }
  audioBuffer_ = audioBuffer;
  applyStartToBuffer();
}

void AudioBufferSourceNode::start(double when, double offset, double duration) {
  AudioScheduledSourceNode::start(when);

  // Spec: both wait for a buffer assigned after start().
  startAwaitingBuffer_ = StartArguments{
      .offset = offset,
      .duration =
          duration >= 0 && std::isfinite(duration) ? std::optional(duration) : std::nullopt};
  applyStartToBuffer();
}

void AudioBufferSourceNode::applyStartToBuffer() {
  if (isEmpty() || !startAwaitingBuffer_) {
    return;
  }
  const auto [offset, duration] = *std::exchange(startAwaitingBuffer_, std::nullopt);

  // Past the (effective) loop end, or past the buffer when not looping, playback starts
  // at that boundary instead.
  bufferProcessor_.seek(offset);

  if (duration) {
    // Spec: `duration` counts buffer content, not context time.
    bufferProcessor_.setDuration(*duration);
  }
}

void AudioBufferSourceNode::disposeSpentBuffer(Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  if (isFinished() && !isEmpty()) {
    disposer.dispose(bufferProcessor_.exchangeBuffer(nullptr));
  }
}

void AudioBufferSourceNode::setOnPositionChangedInterval(int interval) {
  positionChanged_.setIntervalMs(interval, getSampleRate());
}

void AudioBufferSourceNode::assignOnPositionChangedCallbackId(uint64_t callbackId) {
  positionChanged_.assignCallbackId(callbackId);
}

void AudioBufferSourceNode::assignOnLoopEndedCallbackId(uint64_t callbackId) {
  onLoopEndedEvent_.assignCallbackId(callbackId);
}

double AudioBufferSourceNode::getCurrentPosition() const {
  return bufferProcessor_.getTime();
}

void AudioBufferSourceNode::sendLoopEndedEvents() {
  for (int loops = bufferProcessor_.takeLoops(); loops > 0; --loops) {
    onLoopEndedEvent_.dispatchEmptyFromAudioThread();
  }
}

void AudioBufferSourceNode::advanceWithoutRender(const RenderQuantum &quantum) {
  AudioScheduledSourceNode::advanceWithoutRender(quantum);
  disposeSpentBuffer(*quantum.disposer);
}

bool AudioBufferSourceNode::processParamsOnly(const RenderQuantum &quantum) {
  computedPlaybackRateParam_->processKRateParam(quantum);
  // An empty node may have to end now, whatever its start time.
  return !isEmpty();
}

void AudioBufferSourceNode::processNode(const RenderQuantum &quantum) {
  if (isEmpty()) {
    audioBuffer_->zero();
    if (isScheduled()) {
      // An empty node holds no buffers, so there is nothing to dispose.
      playbackState_ = PlaybackState::FINISHED;
      disable();
      return;
    }
    // Nothing to render, but a stop time can still come due.
    advanceWithoutRender(quantum);
    return;
  }

  processBuffer(quantum);

  sendLoopEndedEvents();
  handleStopScheduled();
  disposeSpentBuffer(*quantum.disposer);
}

void AudioBufferSourceNode::processBuffer(const RenderQuantum &quantum) {
  const float speed = pitchCorrection_ ? playbackRateParam_->processKRateParam(quantum)
                                       : computedPlaybackRateParam_->processKRateParam(quantum);

  size_t startOffset = 0;
  size_t offsetLength = 0;
  updatePlaybackInfo(quantum.startFrame, audioBuffer_, quantum.frames, startOffset, offsetLength);

  if (speed == 0.0f || (!isPlaying() && !isStopScheduled())) {
    audioBuffer_->zero();
    return;
  }

  float pitchFactor = 1.0f;
  if (pitchCorrection_) {
    const float semitones = detuneParam_->processKRateParam(quantum) / 100.0f;
    pitchFactor = std::pow(
        2.0f, // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
        semitones / static_cast<float>(SEMITONES_PER_OCTAVE));
  }

  if (bufferProcessor_.process(*audioBuffer_, startOffset, offsetLength, speed, pitchFactor)) {
    playbackState_ = PlaybackState::STOP_SCHEDULED;
  }
  if (isPlaying()) {
    positionChanged_.advance(RENDER_QUANTUM_SIZE, getCurrentPosition());
  }
}

} // namespace audioapi
