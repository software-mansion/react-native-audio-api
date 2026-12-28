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

namespace audioapi {
AudioBufferBaseSourceNode::AudioBufferBaseSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const BaseAudioBufferSourceOptions &options,
    float minPlaybackRate)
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
              minPlaybackRate,
              MOST_POSITIVE_SINGLE_FLOAT,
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
  stretchTailFramesLeft_ = dsp::WsolaStretcher::latencyTailFrames(sampleRate);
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
    if (isScheduled() && endsWhenStartedEmpty()) {
      // An empty node holds no buffers, so there is nothing to dispose.
      playbackState_ = PlaybackState::FINISHED;
      disable();
      return;
    }
    // Nothing to render, but a stop time can still come due.
    advanceWithoutRender(quantum);
    return;
  }

  // apply pitch correction only if the playback rate is not 1.0
  if (pitchCorrection_ && computedPlaybackRateParam_->processKRateParam(quantum) != 1.0f) {
    processWithPitchCorrection(quantum, audioBuffer_);
  } else {
    processWithoutPitchCorrection(quantum, audioBuffer_);
  }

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
  // playback, which uses their spec-defined product. Its intermediate buffer
  // is sized only for |rate| <= MAX_PLAYBACK_RATE.
  const auto rate = std::clamp(
      playbackRateParam_->processKRateParam(quantum),
      -dsp::WsolaStretcher::MAX_PLAYBACK_RATE,
      dsp::WsolaStretcher::MAX_PLAYBACK_RATE);

  const int framesNeededToStretch = std::max(1, static_cast<int>(std::ceil(rate * quantum.frames)));

  playbackRateBuffer_->zero();

  updatePlaybackInfo(
      quantum.startFrame, playbackRateBuffer_, framesNeededToStretch, startOffset, offsetLength);

  if (rate == 0.0f || (!isPlaying() && !isStopScheduled())) {
    processingBuffer->zero();
    return;
  }

  const auto detune = detuneParam_->processKRateParam(quantum) / 100.0f;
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
      static_cast<size_t>(quantum.frames),
      rate,
      pitchFactor);

  if (isPlaying()) {
    positionChanged_.advance(RENDER_QUANTUM_SIZE, getCurrentPosition());
  }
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

void AudioBufferBaseSourceNode::runBufferProcessor(
    DSPAudioBuffer &output,
    size_t startOffset,
    size_t offsetLength,
    float playbackRate,
    bool interpolate) {
  BufferProcessorBase &processor = prepareBufferProcessor(playbackRate);
  processor.setPosition(vReadIndex_);
  processor.process(output, startOffset, offsetLength, playbackRate, interpolate, getSampleRate());
  vReadIndex_ = processor.getPosition();
  onBufferProcessed();
}

} // namespace audioapi
