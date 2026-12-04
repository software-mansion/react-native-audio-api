#include <audioapi/core/AudioParam.h>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioBufferBaseSourceNode.h>
#include <audioapi/core/utils/Constants.h>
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
              context->getSampleRate())),
      playbackRateParam_(
          std::make_shared<AudioParam>(
              options.playbackRate,
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context->getSampleRate())),
      computedPlaybackRateParam_(
          std::make_shared<CompositeAudioParam<combineComputedPlaybackRate>>(
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context->getSampleRate(),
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
  positionChanged_.setIntervalMs(interval, getSampleRate());
}

void AudioBufferBaseSourceNode::assignOnPositionChangedCallbackId(uint64_t callbackId) {
  positionChanged_.assignCallbackId(callbackId);
}

void AudioBufferBaseSourceNode::processNode(BaseAudioContext &context, int framesToProcess) {
  if (isEmpty()) {
    audioBuffer_->zero();
    if (isScheduled() && endsWhenStartedEmpty()) {
      playbackState_ = PlaybackState::FINISHED;
      disable(context);
      return;
    }
    // Nothing to render, but a stop time can still come due.
    advanceWithoutRender(context, framesToProcess);
    return;
  }

  // apply pitch correction only if the playback rate is not 1.0
  if (pitchCorrection_ &&
      computedPlaybackRateParam_->processKRateParam(context.getCurrentTime()) != 1.0f) {
    processWithPitchCorrection(context, audioBuffer_, framesToProcess);
  } else {
    processWithoutPitchCorrection(context, audioBuffer_, framesToProcess);
  }

  handleStopScheduled(context);
}

void AudioBufferBaseSourceNode::processWithPitchCorrection(
    BaseAudioContext &context,
    const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
    int framesToProcess) {
  const double time = context.getCurrentTime();
  size_t startOffset = 0;
  size_t offsetLength = 0;

  if (playbackRateBuffer_ == nullptr) {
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
      context, playbackRateBuffer_, framesNeededToStretch, startOffset, offsetLength);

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
  runBufferProcessor(context, playbackRateBuffer_, startOffset, offsetLength, 1.0f, false);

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
    positionChanged_.advance(RENDER_QUANTUM_SIZE, getCurrentPosition(context));
  }
}

void AudioBufferBaseSourceNode::processWithoutPitchCorrection(
    BaseAudioContext &context,
    const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
    int framesToProcess) {
  size_t startOffset = 0;
  size_t offsetLength = 0;

  auto computedPlaybackRate =
      computedPlaybackRateParam_->processKRateParam(context.getCurrentTime());

  updatePlaybackInfo(context, processingBuffer, framesToProcess, startOffset, offsetLength);

  if (computedPlaybackRate == 0.0f || (!isPlaying() && !isStopScheduled())) {
    processingBuffer->zero();
    return;
  }

  if (std::fabs(computedPlaybackRate) == 1.0) {
    runBufferProcessor(
        context, processingBuffer, startOffset, offsetLength, computedPlaybackRate, false);
  } else {
    runBufferProcessor(
        context, processingBuffer, startOffset, offsetLength, computedPlaybackRate, true);
  }

  if (isPlaying()) {
    positionChanged_.advance(RENDER_QUANTUM_SIZE, getCurrentPosition(context));
  }
}

} // namespace audioapi
