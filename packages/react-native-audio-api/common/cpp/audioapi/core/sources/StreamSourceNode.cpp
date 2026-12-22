#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/StreamSourceNode.h>
#include <audioapi/core/utils/Constants.h>

#include <audioapi/decoding/DecodedFrameReader.h>
#include <audioapi/decoding/DecodingDaemon.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

namespace audioapi {

StreamSourceNode::StreamSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    StreamSourceOptions &options)
    : AudioScheduledSourceNode(context, options),
      volume_(options.volume),
      preservesPitch_(options.preservesPitch),
      positionChanged_(
          context->getEventDispatcher(),
          context->getAudioEventProducer(),
          static_cast<int>(context->getSampleRate() * ON_POSITION_CHANGED_INTERVAL),
          true),
      bufferingStateDispatcher_(
          context->getEventDispatcher(),
          context->getAudioEventProducer(),
          static_cast<int>(context->getSampleRate() * ON_BUFFERING_STATE_DEBOUNCE_INTERVAL)) {
  initDecoder(context, options);
  // Not in the initializer list: the setter rejects rates the converter or a live source does not
  // support, and only the opened decoder knows whether the source is live.
  setPlaybackRate(options.playbackRate);
}

void StreamSourceNode::advancePosition(int framesPlayed) {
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

void StreamSourceNode::assignOnPositionChangedCallbackId(uint64_t callbackId) {
  positionChanged_.assignCallbackId(callbackId);
}

void StreamSourceNode::assignOnBufferingStateChangeCallbackId(uint64_t callbackId) {
  bufferingStateDispatcher_.assignCallbackId(callbackId);
}

void StreamSourceNode::initDecoder(
    const std::shared_ptr<BaseAudioContext> &context,
    StreamSourceOptions &options) {
  decodingDaemon_ = std::make_unique<decoding::DecodingDaemon>(decoding::DecodingDaemonOptions{
      .source = std::move(options.source),
      .contextSampleRate = context->getSampleRate(),
      .loop = options.loop});

  if (!decodingDaemon_->isOpen()) {
    return;
  }

  const decoding::DecodedStreamInfo &info = decodingDaemon_->info();
  outputChannelNumber_ = info.channelCount;
  sampleRate_ = info.sampleRate;
  duration_ = info.duration;
  isLive_ = info.isLive;

  audioBuffer_ = std::make_shared<DSPAudioBuffer>(
      static_cast<size_t>(RENDER_QUANTUM_SIZE), outputChannelNumber_, context->getSampleRate());
  rateConverter_.configure(
      static_cast<size_t>(outputChannelNumber_), static_cast<float>(sampleRate_));
}

void StreamSourceNode::setPlaybackRate(float v) {
  if (isLive_ || !std::isfinite(v) || v < 0.0f ||
      v > dsp::PlaybackRateConverter::MAX_PLAYBACK_RATE) {
    return;
  }

  playbackRate_ = v;
  updateDecoderIdle();
  if (v == 0.0f) {
    // Held on purpose, so not a stall.
    bufferingStateDispatcher_.reset();
  }
}

void StreamSourceNode::updateDecoderIdle() {
  if (decodingDaemon_ == nullptr) {
    return;
  }
  decodingDaemon_->setIdle(isUnscheduled() || isPaused() || playbackRate_ == 0.0f);
}

void StreamSourceNode::finishQuantum() {
  if (volume_ != 1.0f) {
    audioBuffer_->scale(volume_);
  }
  declicker_.process(*audioBuffer_);
}

void StreamSourceNode::renderFrames(decoding::DecodedFrameReader &reader, int framesToProcess) {
  if (rateConverter_.updateMode(playbackRate_, preservesPitch_)) {
    dropReadAhead();
    declicker_.requestRamp();
  }
  const auto outputFrames = static_cast<size_t>(framesToProcess);
  const size_t framesRead =
      readFrames(reader, rateConverter_.getRequiredInputFrames(outputFrames, playbackRate_));
  const size_t framesPlayed =
      rateConverter_.process(framesRead, *audioBuffer_, outputFrames, playbackRate_);
  framesReadAhead_ += framesRead - framesPlayed;
  finishQuantum();

  advancePosition(static_cast<int>(framesPlayed));
}

void StreamSourceNode::renderTail(int framesToProcess) {
  framesUntilLoopStart_.reset();
  currentTime_.store(duration_, std::memory_order_release);
  advancePosition(0);

  const auto frames = static_cast<size_t>(framesToProcess);
  audioBuffer_->zero();

  const size_t drained = rateConverter_.drainOutput(*audioBuffer_, frames, playbackRate_);
  if (drained > 0) {
    // Hold a partial tail's last sample, so the next quantum fades from where the audio stopped.
    for (size_t ch = 0; ch < audioBuffer_->getNumberOfChannels(); ++ch) {
      float *data = audioBuffer_->getChannel(ch)->begin();
      std::fill(data + drained, data + frames, data[drained - 1]);
    }
    finishQuantum();
    return;
  }

  // Over a whole quantum: fading within the rest of a partial tail is too abrupt and clicks.
  declicker_.fadeOut(*audioBuffer_);
  playbackState_ = PlaybackState::STOP_SCHEDULED;
}

void StreamSourceNode::start(double when) {
  AudioScheduledSourceNode::start(when);
  positionChanged_.requestFlush();
  updateDecoderIdle();
}

void StreamSourceNode::pause() {
  AudioScheduledSourceNode::pause();
  updateDecoderIdle();
  // A deliberate pause is not a stall.
  bufferingStateDispatcher_.reset();
}

void StreamSourceNode::disable() {
  if (decodingDaemon_ != nullptr) {
    decodingDaemon_->requestStop();
  }

  bufferingStateDispatcher_.reset();

  AudioScheduledSourceNode::disable();
}

void StreamSourceNode::seekToTime(double seconds) {
  if (decodingDaemon_ == nullptr) {
    return;
  }
  // The daemon reports the requested time as the new position, so it has to be one in the file.
  const double end = duration_ > 0.0 ? duration_ : std::numeric_limits<double>::infinity();
  decodingDaemon_->requestSeek(std::clamp(seconds, 0.0, end));
}

void StreamSourceNode::advanceWithoutRender(const RenderQuantum &quantum) {
  AudioScheduledSourceNode::advanceWithoutRender(quantum);
  if (isFinished()) {
    releaseDecoder(*quantum.disposer);
  }
}

void StreamSourceNode::releaseDecoder(graph::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  if (decodingDaemon_ != nullptr) {
    // When the queue is full, advanceWithoutRender() tries again next quantum.
    (void)disposer.tryDispose(decodingDaemon_);
  }
}

size_t StreamSourceNode::readFrames(decoding::DecodedFrameReader &reader, size_t frameCount) {
  const decoding::ReadResult result = reader.read(rateConverter_.getInputBuffer(), 0, frameCount);
  // Keep a restart not heard yet: a file shorter than the warm-up would put the wrap off forever.
  if (result.framesBeforeLoopStart.has_value() && !framesUntilLoopStart_.has_value()) {
    framesUntilLoopStart_ = framesReadAhead_ + *result.framesBeforeLoopStart;
  }
  return result.count;
}

void StreamSourceNode::continueFromSeek(decoding::DecodedFrameReader &reader) {
  currentTime_.store(reader.acknowledgeSeek(), std::memory_order_release);
  framesUntilLoopStart_.reset();
  rateConverter_.reset();
  dropReadAhead();
  declicker_.requestRamp();
  positionChanged_.requestFlush();
}

void StreamSourceNode::dropReadAhead() {
  framesReadAhead_ = 0;
  if (framesUntilLoopStart_.has_value()) {
    // The frames up to the restart went with the converter's input.
    framesUntilLoopStart_ = 0;
  }
}

void StreamSourceNode::renderSilence() {
  declicker_.fadeOut(*audioBuffer_);
  // Not before the first frame: the start of the file is not a jump, and a ramp would dull it.
  if (currentTime_.load() > 0.0) {
    declicker_.requestRamp();
  }
}

void StreamSourceNode::renderHeldPlayhead() {
  renderSilence();

  if (isStopScheduled()) {
    handleStopScheduled();
  }
}

void StreamSourceNode::processNode(const RenderQuantum &quantum) {
  render(quantum);
  if (isFinished()) {
    releaseDecoder(*quantum.disposer);
  }
}

void StreamSourceNode::render(const RenderQuantum &quantum) {
  const int framesToProcess = quantum.frames;
  decoding::DecodedFrameReader *reader =
      decodingDaemon_ != nullptr ? decodingDaemon_->tryGetReader() : nullptr;
  if (reader == nullptr) [[unlikely]] {
    renderSilence();
    return;
  }

  size_t startOffset, offsetLength = 0;
  updatePlaybackInfo(quantum.startFrame, audioBuffer_, framesToProcess, startOffset, offsetLength);

  if (!isPlaying() && !isStopScheduled()) {
    renderSilence();
    return;
  }

  if (playbackRate_ == 0.0f) {
    // A seek moves the held playhead too; its frames wait for a nonzero rate.
    if (reader->peekChunkType() == decoding::ChunkType::SEEK_START) {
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
    renderSilence();
    return;
  }

  if (*chunkType == decoding::ChunkType::END_OF_STREAM) {
    renderTail(framesToProcess);
  } else {
    if (*chunkType == decoding::ChunkType::SEEK_START) {
      continueFromSeek(*reader);
    }
    renderFrames(*reader, framesToProcess);
  }

  if (isStopScheduled()) {
    handleStopScheduled();
  }
}

} // namespace audioapi
