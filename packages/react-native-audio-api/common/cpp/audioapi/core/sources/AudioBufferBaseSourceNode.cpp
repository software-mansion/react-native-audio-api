#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/sources/AudioBufferBaseSourceNode.h>
#include <audioapi/core/sources/buffer/BufferProcessorBase.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/utils/Constants.h>

#include <audioapi/dsp/WsolaStretcher.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

namespace audioapi {
AudioBufferBaseSourceNode::AudioBufferBaseSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const BaseAudioBufferSourceOptions &options)
    : AudioScheduledSourceNode(context, options),
      vReadIndex_(0.0),
      pitchCorrection_(options.pitchCorrection),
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
              options.pitchCorrection ? dsp::WsolaStretcher::MAX_PLAYBACK_RATE
                                      : MOST_POSITIVE_SINGLE_FLOAT,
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
          static_cast<int>(context->getSampleRate())) {
  setOnPositionChangedInterval(options.onpositionchangedInterval);
}

void AudioBufferBaseSourceNode::initStretch(
    size_t channelCount,
    float sampleRate,
    const std::shared_ptr<DSPAudioBuffer> &playbackRateBuffer) {
  wsolaStretcher_.configure(channelCount, sampleRate);
  playbackRateBuffer_ = playbackRateBuffer;
}

std::shared_ptr<AudioParam> AudioBufferBaseSourceNode::getDetuneParam() const {
  return detuneParam_;
}

std::shared_ptr<AudioParam> AudioBufferBaseSourceNode::getPlaybackRateParam() const {
  return playbackRateParam_;
}

void AudioBufferBaseSourceNode::setOnPositionChangedInterval(int interval) {
  positionChanged_.setIntervalMs(interval, getSampleRate());
}

void AudioBufferBaseSourceNode::assignOnPositionChangedCallbackId(uint64_t callbackId) {
  positionChanged_.assignCallbackId(callbackId);
}

void AudioBufferBaseSourceNode::advanceWithoutRender(const RenderQuantum &quantum) {
  AudioScheduledSourceNode::advanceWithoutRender(quantum);
  if (isFinished()) {
    disposeSpentBuffers(*quantum.disposer);
  }
}

bool AudioBufferBaseSourceNode::processParamsOnly(const RenderQuantum &quantum) {
  computedPlaybackRateParam_->processKRateParam(quantum);
  // An empty node may have to end now, whatever its start time.
  return !isEmpty();
}

void AudioBufferBaseSourceNode::processNode(const RenderQuantum &quantum) {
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

  if (pitchCorrection_) {
    processWithPitchCorrection(quantum, audioBuffer_);
  } else {
    processWithoutPitchCorrection(quantum, audioBuffer_);
  }

  onQuantumPlayed();
  handleStopScheduled();
  disposeSpentBuffers(*quantum.disposer);
}

void AudioBufferBaseSourceNode::processWithPitchCorrection(
    const RenderQuantum &quantum,
    const std::shared_ptr<DSPAudioBuffer> &processingBuffer) {
  size_t startOffset = 0;
  size_t offsetLength = 0;

  if (playbackRateBuffer_ == nullptr) {
    processingBuffer->zero();
    return;
  }
  // WSOLA receives playback speed and pitch as separate inputs, unlike regular
  // playback, which uses their spec-defined product.
  const float rate = playbackRateParam_->processKRateParam(quantum);

  updatePlaybackInfo(
      quantum.startFrame, processingBuffer, quantum.frames, startOffset, offsetLength);

  if (rate == 0.0f || (!isPlaying() && !isStopScheduled())) {
    processingBuffer->zero();
    return;
  }

  const auto detune = detuneParam_->processKRateParam(quantum) / 100.0f;
  const float pitchFactor = std::pow(
      2.0f, // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
      detune / static_cast<float>(SEMITONES_PER_OCTAVE));

  const bool stopTimeReached = isStopScheduled();

  const double framesPlayed = static_cast<double>(rate) * static_cast<double>(offsetLength);
  const bool isWholeInputRead = readAhead(
      framesPlayed + static_cast<double>(wsolaStretcher_.getLookAheadFrames(rate, pitchFactor)),
      offsetLength,
      pitchFactor);

  std::optional<size_t> framesUntilEnd;
  if (isWholeInputRead) {
    // As many frames as the source would last without pitch correction.
    constexpr double ROUNDING_SLACK = 1e-6;
    framesUntilEnd = static_cast<size_t>(std::max(
        0.0, std::ceil(stretcherHeldFrames_ / static_cast<double>(rate) - ROUNDING_SLACK)));
  }
  wsolaStretcher_.process(
      *playbackRateBuffer_, 0, *processingBuffer, offsetLength, rate, pitchFactor, framesUntilEnd);
  stretcherHeldFrames_ = std::max(0.0, stretcherHeldFrames_ - framesPlayed);

  const bool endsNow = stopTimeReached || (framesUntilEnd && *framesUntilEnd <= offsetLength);
  playbackState_ = endsNow ? PlaybackState::STOP_SCHEDULED : PlaybackState::PLAYING;
  delayOutput(*processingBuffer, startOffset, offsetLength);
  if (isPlaying()) {
    positionChanged_.advance(RENDER_QUANTUM_SIZE, getCurrentPosition());
  }
}

void AudioBufferBaseSourceNode::delayOutput(
    DSPAudioBuffer &output,
    size_t startOffset,
    size_t offsetLength) {
  if (startOffset == 0) {
    return;
  }
  for (size_t ch = 0; ch < output.getNumberOfChannels(); ++ch) {
    output.getChannel(ch)->copyWithin(0, startOffset, offsetLength);
  }
  output.zero(0, startOffset);
}

bool AudioBufferBaseSourceNode::readAhead(double frames, size_t outputFrames, float pitchFactor) {
  size_t framesRead = 0;
  // After a drop from a high rate, what is synthesized next can lie beyond the usual look-ahead.
  while (!wsolaStretcher_.prime(*playbackRateBuffer_, framesRead, outputFrames, pitchFactor) ||
         stretcherHeldFrames_ < frames) {
    framesRead = runBufferProcessor(*playbackRateBuffer_, 0, RENDER_QUANTUM_SIZE, 1.0f, false);
    stretcherHeldFrames_ += static_cast<double>(framesRead);
    if (framesRead < RENDER_QUANTUM_SIZE) {
      // Nothing more to wait for, however little there is.
      wsolaStretcher_.prime(*playbackRateBuffer_, framesRead, 0, pitchFactor);
      return true;
    }
  }
  return false;
}

size_t AudioBufferBaseSourceNode::dropReadAhead() {
  const size_t frames = wsolaStretcher_.dropUnusedInput(static_cast<size_t>(stretcherHeldFrames_));
  stretcherHeldFrames_ -= static_cast<double>(frames);
  return frames;
}

void AudioBufferBaseSourceNode::processWithoutPitchCorrection(
    const RenderQuantum &quantum,
    const std::shared_ptr<DSPAudioBuffer> &processingBuffer) {
  size_t startOffset = 0;
  size_t offsetLength = 0;

  auto computedPlaybackRate = computedPlaybackRateParam_->processKRateParam(quantum);

  updatePlaybackInfo(
      quantum.startFrame, processingBuffer, quantum.frames, startOffset, offsetLength);

  if (computedPlaybackRate == 0.0f || (!isPlaying() && !isStopScheduled())) {
    processingBuffer->zero();
    return;
  }

  const bool interpolate = std::fabs(computedPlaybackRate) != 1.0f;
  runBufferProcessor(
      *processingBuffer, startOffset, offsetLength, computedPlaybackRate, interpolate);

  if (isPlaying()) {
    positionChanged_.advance(RENDER_QUANTUM_SIZE, getCurrentPosition());
  }
}

size_t AudioBufferBaseSourceNode::runBufferProcessor(
    DSPAudioBuffer &output,
    size_t startOffset,
    size_t offsetLength,
    float playbackRate,
    bool interpolate) {
  BufferProcessorBase &processor = prepareBufferProcessor(playbackRate);
  processor.setPosition(vReadIndex_);
  const size_t framesRendered = processor.process(
      output, startOffset, offsetLength, playbackRate, interpolate, getSampleRate());
  vReadIndex_ = processor.getPosition();
  onBufferProcessed();
  return framesRendered;
}

} // namespace audioapi
