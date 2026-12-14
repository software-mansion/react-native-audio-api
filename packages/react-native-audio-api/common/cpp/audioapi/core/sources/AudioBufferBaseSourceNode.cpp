#include <audioapi/core/AudioParam.h>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioBufferBaseSourceNode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/buffer/BufferProcessorBase.h>
#include <audioapi/types/NodeOptions.h>
#include <audioapi/utils/AudioArray.hpp>

#include <audioapi/dsp/WsolaTimeStretcher.h>
#include <algorithm>
#include <cmath>
#include <memory>

namespace audioapi {
AudioBufferBaseSourceNode::AudioBufferBaseSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const BaseAudioBufferSourceOptions &options)
    : AudioScheduledSourceNode(context, options),
      vReadIndex_(0.0),
      pitchCorrection_(options.pitchCorrection),
      detuneParam_(
          std::make_shared<AudioParam>(
              options.detune,
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context)),
      playbackRateParam_(
          std::make_shared<AudioParam>(
              options.playbackRate,
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context)),
      computedPlaybackRateParam_(
          std::make_shared<CompositeAudioParam<combineComputedPlaybackRate>>(
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context,
              playbackRateParam_,
              detuneParam_)),
      positionChanged_(
          context->getAudioEventHandlerRegistry(),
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
  stretchTailFramesLeft_ = WsolaTimeStretcher::latencyTailFrames(sampleRate);
}

std::shared_ptr<AudioParam> AudioBufferBaseSourceNode::getDetuneParam() const {
  return detuneParam_;
}

std::shared_ptr<AudioParam> AudioBufferBaseSourceNode::getPlaybackRateParam() const {
  return playbackRateParam_;
}

void AudioBufferBaseSourceNode::setOnPositionChangedInterval(int interval) {
  positionChanged_.setIntervalMs(interval, getContextSampleRate());
}

void AudioBufferBaseSourceNode::assignOnPositionChangedCallbackId(uint64_t callbackId) {
  positionChanged_.assignCallbackId(callbackId);
}

void AudioBufferBaseSourceNode::processNode(int framesToProcess) {
  std::shared_ptr<BaseAudioContext> context = context_.lock();
  if (context == nullptr) {
    audioBuffer_->zero();
    return;
  }

  if (isEmpty()) {
    audioBuffer_->zero();
    if (isScheduled() && endsWhenStartedEmpty()) {
      playbackState_ = PlaybackState::FINISHED;
      disable();
      return;
    }
    // Nothing to render, but a stop time can still come due.
    advanceWithoutRender(context->getCurrentSampleFrame());
    return;
  }

  // Param caches include time in their key, so every read in this quantum must
  // use the same value.
  const double time = context->getCurrentTime();

  // apply pitch correction only if the playback rate is not 1.0
  if (pitchCorrection_ && computedPlaybackRateParam_->processKRateParam(time) != 1.0f) {
    processWithPitchCorrection(audioBuffer_, framesToProcess, time);
  } else {
    processWithoutPitchCorrection(audioBuffer_, framesToProcess, time);
  }

  handleStopScheduled();
}

void AudioBufferBaseSourceNode::processWithPitchCorrection(
    const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
    int framesToProcess,
    double time) {
  size_t startOffset = 0;
  size_t offsetLength = 0;

  std::shared_ptr<BaseAudioContext> context = context_.lock();
  if (context == nullptr || playbackRateBuffer_ == nullptr) {
    processingBuffer->zero();
    return;
  }
  // WSOLA receives playback speed and pitch as separate inputs, unlike regular
  // playback, which uses their spec-defined product. Its intermediate buffer
  // is sized only for |rate| <= MAX_PLAYBACK_RATE.
  const auto rate = std::clamp(
      playbackRateParam_->processKRateParam(time),
      -WsolaTimeStretcher::MAX_PLAYBACK_RATE,
      WsolaTimeStretcher::MAX_PLAYBACK_RATE);

  const int framesNeededToStretch =
      std::max(1, static_cast<int>(std::ceil(rate * framesToProcess)));

  playbackRateBuffer_->zero();

  updatePlaybackInfo(
      playbackRateBuffer_,
      framesNeededToStretch,
      startOffset,
      offsetLength,
      context->getSampleRate(),
      context->getCurrentSampleFrame());

  if (rate == 0.0f || (!isPlaying() && !isStopScheduled())) {
    processingBuffer->zero();
    return;
  }

  const auto detune = detuneParam_->processKRateParam(time) / 100.0f;
  const float pitchFactor = std::pow(
      2.0f, // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
      detune / static_cast<float>(SEMITONES_PER_OCTAVE));

  const bool stopTimeReached = isStopScheduled();
  // WSOLA applies the speed, so the source reads forward at its natural rate.
  runBufferProcessor(*playbackRateBuffer_, startOffset, offsetLength, 1.0f, false);

  // The source ran dry (as opposed to stop() time arriving), but the stretcher still
  // holds audio. The processor has already zero-filled the rest of the input, so keep
  // feeding that silence until the tail has drained, then let the node finish.
  const bool sourceRanDry = !stopTimeReached && isStopScheduled();
  if (sourceRanDry && stretchTailFramesLeft_ > 0) {
    playbackState_ = PlaybackState::PLAYING;
    stretchTailFramesLeft_ -=
        std::min(stretchTailFramesLeft_, static_cast<size_t>(framesNeededToStretch));
  }

  wsolaStretcher_.process(
      *playbackRateBuffer_,
      static_cast<size_t>(framesNeededToStretch),
      *processingBuffer,
      static_cast<size_t>(framesToProcess),
      rate,
      pitchFactor);

  if (isPlaying()) {
    positionChanged_.advance(RENDER_QUANTUM_SIZE, getCurrentPosition());
  }
}

void AudioBufferBaseSourceNode::processWithoutPitchCorrection(
    const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
    int framesToProcess,
    double time) {
  size_t startOffset = 0;
  size_t offsetLength = 0;

  std::shared_ptr<BaseAudioContext> context = context_.lock();
  if (context == nullptr) {
    processingBuffer->zero();
    return;
  }

  auto computedPlaybackRate = computedPlaybackRateParam_->processKRateParam(time);

  updatePlaybackInfo(
      processingBuffer,
      framesToProcess,
      startOffset,
      offsetLength,
      context->getSampleRate(),
      context->getCurrentSampleFrame());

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

void AudioBufferBaseSourceNode::runBufferProcessor(
    DSPAudioBuffer &output,
    size_t startOffset,
    size_t offsetLength,
    float playbackRate,
    bool interpolate) {
  BufferProcessorBase &processor = prepareBufferProcessor(playbackRate);
  processor.setPosition(vReadIndex_);
  processor.process(
      output, startOffset, offsetLength, playbackRate, interpolate, getContextSampleRate());
  vReadIndex_ = processor.getPosition();
  onBufferProcessed();
}

} // namespace audioapi
