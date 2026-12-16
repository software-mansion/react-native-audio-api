#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/StreamingSourceNode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/utils/AudioBuffer.hpp>

#include <audioapi/decoding/DecodedFrameReader.h>
#include <audioapi/decoding/DecodingDaemon.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

namespace audioapi {

StreamingSourceNode::StreamingSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    AudioFileSourceOptions &options)
    : AudioScheduledSourceNode(context, options),
      volume_(options.volume),
      preservesPitch_(options.preservesPitch),
      positionChanged_(
          context->getAudioEventHandlerRegistry(),
          context->getAudioEventProducer(),
          static_cast<int>(context->getSampleRate() * ON_POSITION_CHANGED_INTERVAL),
          true),
      bufferingStateDispatcher_(
          context->getAudioEventHandlerRegistry(),
          context->getAudioEventProducer(),
          static_cast<int>(context->getSampleRate() * ON_BUFFERING_STATE_DEBOUNCE_INTERVAL)) {
  // Not in the initializer list: playbackRateBuffer_ is sized for the rates the setter accepts.
  setPlaybackRate(options.playbackRate);
  initDecoder(context, options);
}

void StreamingSourceNode::advancePosition(int framesPlayed) {
  double position = currentTime_.load();
  auto framesToAdd = static_cast<size_t>(framesPlayed);
  if (framesUntilLoopStart_.has_value()) {
    if (framesToAdd < *framesUntilLoopStart_) {
      *framesUntilLoopStart_ -= framesToAdd;
    } else {
      position = 0.0;
      framesToAdd -= *framesUntilLoopStart_;
      framesUntilLoopStart_.reset();
      positionChanged_.requestFlush();
    }
  }
  position += static_cast<double>(framesToAdd) / sampleRate_;
  currentTime_.store(position);
  positionChanged_.advance(framesPlayed, position);
}

void StreamingSourceNode::assignOnPositionChangedCallbackId(uint64_t callbackId) {
  positionChanged_.assignCallbackId(callbackId);
}

void StreamingSourceNode::assignOnBufferingStateChangeCallbackId(uint64_t callbackId) {
  bufferingStateDispatcher_.assignCallbackId(callbackId);
}

void StreamingSourceNode::initDecoder(
    const std::shared_ptr<BaseAudioContext> &context,
    AudioFileSourceOptions &options) {
  decodingDaemon_ = std::make_unique<DecodingDaemon>(DecodingDaemonOptions{
      .source = std::move(options.source),
      .contextSampleRate = context->getSampleRate(),
      .loop = options.loop});

  if (!decodingDaemon_->isOpen()) {
    return;
  }

  const DecodedStreamInfo &info = decodingDaemon_->info();
  outputChannelNumber_ = info.channelCount;
  sampleRate_ = info.sampleRate;
  duration_ = info.duration;
  isLive_ = info.isLive;

  audioBuffer_ = std::make_shared<DSPAudioBuffer>(
      static_cast<size_t>(RENDER_QUANTUM_SIZE), outputChannelNumber_, context->getSampleRate());
  wsolaStretcher_.configure(
      static_cast<size_t>(outputChannelNumber_), static_cast<float>(sampleRate_));
  // Worst case of one render: a quantum at the maximum rate plus a full WSOLA warm-up.
  const auto maxRateQuantumFrames = static_cast<size_t>(
      std::ceil(WsolaStretcher::MAX_PLAYBACK_RATE * static_cast<float>(RENDER_QUANTUM_SIZE)));
  playbackRateBuffer_ = DSPAudioBuffer(
      maxRateQuantumFrames + wsolaStretcher_.getRequiredInputFrames(),
      outputChannelNumber_,
      context->getSampleRate());
}

void StreamingSourceNode::setPlaybackRate(float v) {
  if (!std::isfinite(v) || v < 0.0f || v > WsolaStretcher::MAX_PLAYBACK_RATE) {
    return;
  }

  playbackRate_ = v;
  updateDecoderIdle();
  if (v == 0.0f) {
    // Held on purpose, so not a stall.
    bufferingStateDispatcher_.reset();
  }
}

void StreamingSourceNode::updateDecoderIdle() {
  if (decodingDaemon_ == nullptr) {
    return;
  }
  decodingDaemon_->setIdle(isUnscheduled() || isPaused() || playbackRate_ == 0.0f);
}

StreamingSourceNode::RateConversionMode StreamingSourceNode::updateRateConversionMode() {
  RateConversionMode mode = RateConversionMode::Passthrough;
  if (!preservesPitch_) {
    mode = RateConversionMode::Resample;
  } else if (playbackRate_ != 1.0f) {
    mode = RateConversionMode::Wsola;
  }

  if (mode != lastRateConversionMode_) {
    resetRateConversion();
    lastRateConversionMode_ = mode;
    modeTransitionPending_ = true;
  }

  return mode;
}

void StreamingSourceNode::rampFromLastOutputFrame() {
  const size_t frames = audioBuffer_->getSize();
  const size_t channels = std::min(audioBuffer_->getNumberOfChannels(), lastOutputFrame_.size());
  for (size_t ch = 0; ch < channels; ++ch) {
    float *data = audioBuffer_->getChannel(ch)->begin();
    const float start = lastOutputFrame_[ch];
    for (size_t frame = 0; frame < frames; ++frame) {
      const float mix = static_cast<float>(frame + 1) / static_cast<float>(frames);
      data[frame] = start + (data[frame] - start) * mix;
    }
  }
}

void StreamingSourceNode::captureLastOutputFrame() {
  const size_t lastFrame = audioBuffer_->getSize() - 1;
  const size_t channels = std::min(audioBuffer_->getNumberOfChannels(), lastOutputFrame_.size());
  for (size_t ch = 0; ch < channels; ++ch) {
    lastOutputFrame_[ch] = audioBuffer_->getChannel(ch)->begin()[lastFrame];
  }
}

void StreamingSourceNode::finishQuantum() {
  if (volume_ != 1.0f) {
    audioBuffer_->scale(volume_);
  }
  if (std::exchange(modeTransitionPending_, false)) {
    rampFromLastOutputFrame();
  }
  captureLastOutputFrame();
}

void StreamingSourceNode::fadeOutQuantum() {
  audioBuffer_->zero();
  rampFromLastOutputFrame();
  captureLastOutputFrame();
}

void StreamingSourceNode::handleEndOfStreamPlayback(int framesToProcess) {
  const auto frames = static_cast<size_t>(framesToProcess);
  audioBuffer_->zero();

  const size_t drained = drainRateConversion(frames);
  if (drained > 0) {
    // Hold a partial tail's last sample, so the next call fades from where the audio stopped.
    for (size_t ch = 0; ch < audioBuffer_->getNumberOfChannels(); ++ch) {
      float *data = audioBuffer_->getChannel(ch)->begin();
      std::fill(data + drained, data + frames, data[drained - 1]);
    }
    finishQuantum();
    return;
  }

  // Over a whole quantum: fading within the rest of a partial tail is too abrupt and clicks.
  fadeOutQuantum();
  resetRateConversion();
  endOfStreamPhase_ = EndOfStreamPhase::StopPending;
}

size_t StreamingSourceNode::drainRateConversion(size_t frames) {
  switch (lastRateConversionMode_) {
    case RateConversionMode::Passthrough:
      return 0;
    case RateConversionMode::Resample:
      return linearStretcher_.drainOutput(*audioBuffer_, frames, playbackRate_);
    case RateConversionMode::Wsola:
      return wsolaStretcher_.drainOutput(*audioBuffer_, frames, playbackRate_);
  }
  return 0;
}

void StreamingSourceNode::start(double when) {
  AudioScheduledSourceNode::start(when);
  endOfStreamPhase_ = EndOfStreamPhase::None;
  positionChanged_.requestFlush();
  updateDecoderIdle();
}

void StreamingSourceNode::pause() {
  AudioScheduledSourceNode::pause();
  updateDecoderIdle();
  // A deliberate pause is not a stall.
  bufferingStateDispatcher_.reset();
}

void StreamingSourceNode::disable() {
  if (decodingDaemon_ != nullptr) {
    decodingDaemon_->requestStop();
  }

  endOfStreamPhase_ = EndOfStreamPhase::None;
  bufferingStateDispatcher_.reset();

  AudioScheduledSourceNode::disable();
}

void StreamingSourceNode::seekToTime(double seconds) {
  if (decodingDaemon_ == nullptr) {
    return;
  }
  endOfStreamPhase_ = EndOfStreamPhase::None;
  decodingDaemon_->requestSeek(seconds);
}

void StreamingSourceNode::advanceWithoutRender(const RenderQuantum &quantum) {
  AudioScheduledSourceNode::advanceWithoutRender(quantum);
  if (isFinished()) {
    releaseDecoder(*quantum.disposer);
  }
}

void StreamingSourceNode::releaseDecoder(utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  if (decodingDaemon_ != nullptr) {
    // When the queue is full, advanceWithoutRender() tries again next quantum.
    (void)disposer.tryDispose(decodingDaemon_);
  }
}

size_t StreamingSourceNode::renderWithWsolaPitchPreservation(
    DecodedFrameReader &reader,
    int framesToProcess) {
  const auto requestedInputFrames =
      static_cast<size_t>(std::ceil(playbackRate_ * static_cast<float>(framesToProcess)));
  const size_t bufferedInputFrames = wsolaStretcher_.getBufferedInputFrames();
  const size_t requiredInputFrames = wsolaStretcher_.getRequiredInputFrames();
  const size_t warmupFramesNeeded =
      bufferedInputFrames < requiredInputFrames ? requiredInputFrames - bufferedInputFrames : 0;
  const size_t inputFrames =
      readFrames(reader, playbackRateBuffer_, 0, requestedInputFrames + warmupFramesNeeded);
  // Called even without new input: the WSOLA stretcher may still hold output from earlier quanta.
  wsolaStretcher_.process(
      playbackRateBuffer_,
      inputFrames,
      *audioBuffer_,
      static_cast<size_t>(framesToProcess),
      playbackRate_);

  const size_t playedFrames = std::min(inputFrames, requestedInputFrames);
  framesReadAhead_ += inputFrames - playedFrames;
  return playedFrames;
}

size_t StreamingSourceNode::renderPassthrough(DecodedFrameReader &reader, int framesToProcess) {
  const auto outputFrames = static_cast<size_t>(framesToProcess);
  const size_t framesRead = readFrames(reader, *audioBuffer_, 0, outputFrames);
  audioBuffer_->zero(framesRead, outputFrames - framesRead);
  return framesRead;
}

size_t StreamingSourceNode::renderWithoutPitchPreservation(
    DecodedFrameReader &reader,
    int framesToProcess) {
  const auto outputFrames = static_cast<size_t>(framesToProcess);
  const size_t inputFrames = readFrames(
      reader,
      playbackRateBuffer_,
      0,
      linearStretcher_.getRequiredInputFrames(outputFrames, playbackRate_));
  linearStretcher_.process(
      playbackRateBuffer_, inputFrames, *audioBuffer_, outputFrames, playbackRate_);
  return inputFrames;
}

size_t StreamingSourceNode::readFrames(
    DecodedFrameReader &reader,
    DSPAudioBuffer &destination,
    size_t destinationOffset,
    size_t frameCount) {
  const ReadResult result = reader.read(destination, destinationOffset, frameCount);
  // Keep a restart not heard yet: a file shorter than the warm-up would put the wrap off forever.
  if (result.framesBeforeLoopStart.has_value() && !framesUntilLoopStart_.has_value()) {
    framesUntilLoopStart_ = framesReadAhead_ + *result.framesBeforeLoopStart;
  }
  return result.count;
}

void StreamingSourceNode::continueFromSeek(DecodedFrameReader &reader) {
  currentTime_.store(reader.acknowledgeSeek(), std::memory_order_release);
  framesUntilLoopStart_.reset();
  resetRateConversion();
  positionChanged_.requestFlush();
}

void StreamingSourceNode::resetRateConversion() {
  wsolaStretcher_.reset();
  linearStretcher_.reset();
  framesReadAhead_ = 0;
  if (framesUntilLoopStart_.has_value()) {
    // The frames up to the restart went with the WSOLA stretcher's input.
    framesUntilLoopStart_ = 0;
  }
}

DecodedFrameReader *StreamingSourceNode::renderPreflight(int framesToProcess) {
  if (endOfStreamPhase_ == EndOfStreamPhase::StopPending) {
    endOfStreamPhase_ = EndOfStreamPhase::None;
    playbackState_ = PlaybackState::STOP_SCHEDULED;
    handleStopScheduled();
    audioBuffer_->zero();
    return nullptr;
  }

  // At rate 0 the tail is held like any other audio.
  if (endOfStreamPhase_ == EndOfStreamPhase::Draining && playbackRate_ != 0.0f) {
    handleEndOfStreamPlayback(framesToProcess);
    return nullptr;
  }

  DecodedFrameReader *reader =
      decodingDaemon_ != nullptr ? decodingDaemon_->tryGetReader() : nullptr;
  if (reader == nullptr) {
    audioBuffer_->zero();
  }
  return reader;
}

void StreamingSourceNode::renderHeldPlayhead() {
  fadeOutQuantum();
  // Fades the audio back in once the rate is nonzero again.
  modeTransitionPending_ = true;

  if (isStopScheduled()) {
    handleStopScheduled();
  }
}

void StreamingSourceNode::processNode(const RenderQuantum &quantum) {
  render(quantum);
  if (isFinished()) {
    releaseDecoder(*quantum.disposer);
  }
}

void StreamingSourceNode::render(const RenderQuantum &quantum) {
  const int framesToProcess = quantum.frames;
  DecodedFrameReader *reader = renderPreflight(framesToProcess);
  if (reader == nullptr) {
    return;
  }

  size_t startOffset = 0;
  size_t offsetLength = 0;
  updatePlaybackInfo(quantum.startFrame, audioBuffer_, framesToProcess, startOffset, offsetLength);

  if (!isPlaying() && !isStopScheduled()) {
    audioBuffer_->zero();
    return;
  }

  if (playbackRate_ == 0.0f) {
    // A seek moves the held playhead too; its frames wait for a nonzero rate.
    if (reader->peekChunkType() == ChunkType::SEEK_START) {
      continueFromSeek(*reader);
      advancePosition(0);
    }
    renderHeldPlayhead();
    return;
  }

  if (startOffset > 0) {
    audioBuffer_->zero(0, startOffset);
  }

  const auto chunkType = reader->peekChunkType();
  bufferingStateDispatcher_.advance(/* hasData */ chunkType.has_value(), framesToProcess);
  if (!chunkType.has_value()) {
    audioBuffer_->zero();
    return;
  }

  if (*chunkType == ChunkType::END_OF_STREAM) {
    framesUntilLoopStart_.reset();
    currentTime_.store(duration_, std::memory_order_release);
    advancePosition(0);

    endOfStreamPhase_ = EndOfStreamPhase::Draining;
    handleEndOfStreamPlayback(framesToProcess);
    return;
  }

  if (*chunkType == ChunkType::SEEK_START) {
    continueFromSeek(*reader);
  }

  size_t sourceFramesConsumed = 0;
  switch (updateRateConversionMode()) {
    case RateConversionMode::Passthrough:
      sourceFramesConsumed = renderPassthrough(*reader, framesToProcess);
      break;
    case RateConversionMode::Resample:
      sourceFramesConsumed = renderWithoutPitchPreservation(*reader, framesToProcess);
      break;
    case RateConversionMode::Wsola:
      sourceFramesConsumed = renderWithWsolaPitchPreservation(*reader, framesToProcess);
      break;
  }
  finishQuantum();

  advancePosition(static_cast<int>(sourceFramesConsumed));

  if (isStopScheduled()) {
    handleStopScheduled();
  }
}

} // namespace audioapi
