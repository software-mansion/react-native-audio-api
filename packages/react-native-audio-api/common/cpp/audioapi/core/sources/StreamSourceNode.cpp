#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/StreamSourceNode.h>
#include <audioapi/utils/Constants.h>

#include <audioapi/decoding/DecodedFrameReader.h>
#include <audioapi/decoding/DecodingDaemon.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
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
  // Not in the initializer list: the setter rejects rates the stretcher or a live source does not
  // support, and only the opened decoder knows whether the source is live.
  setPlaybackRate(options.playbackRate);
}

void StreamSourceNode::updatePosition(double position, int framesPlayed) {
  if (position < currentTime_.load()) {
    // A loop restart.
    positionChanged_.requestFlush();
  }
  currentTime_.store(position, std::memory_order_release);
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
  stretcher_.configure(static_cast<size_t>(outputChannelNumber_), static_cast<float>(sampleRate_));
}

void StreamSourceNode::setPlaybackRate(float v) {
  if (isLive_ || !std::isfinite(v) || v < 0.0f || v > dsp::Wsola::MAX_PLAYBACK_RATE) {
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

void StreamSourceNode::renderFrames(
    decoding::DecodedFrameReader &reader,
    size_t startOffset,
    size_t frames) {
  size_t framesRendered = 0;
  if (!reader.isAwaitingSeek()) {
    const float pitchFactor = preservesPitch_ ? 1.0f : playbackRate_;
    framesRendered =
        stretcher_.render(reader, *audioBuffer_, startOffset, frames, playbackRate_, pitchFactor);
  }
  const bool hasEnded = reader.hasEnded() && stretcher_.heldFrames() == 0.0;
  bufferingStateDispatcher_.advance(
      /* hasData */ framesRendered > 0 || hasEnded, static_cast<int>(audioBuffer_->getSize()));

  if (framesRendered > 0) {
    if (!hasEnded) {
      // Ran dry: hold the last sample, so the next quantum fades from where the audio stopped.
      // Fading within the rest of this one is too abrupt and clicks.
      for (size_t ch = 0; ch < audioBuffer_->getNumberOfChannels(); ++ch) {
        float *data = audioBuffer_->getChannel(ch)->begin() + startOffset;
        std::fill(data + framesRendered, data + frames, data[framesRendered - 1]);
      }
    }
    finishQuantum();
  } else {
    renderSilence();
  }

  if (hasEnded) {
    playbackState_ = PlaybackState::STOP_SCHEDULED;
  } else if (framesRendered == 0) {
    return;
  }

  updatePosition(
      hasEnded ? duration_ : reader.getPosition(stretcher_.heldFrames(), sampleRate_),
      static_cast<int>(std::lround(playbackRate_ * static_cast<float>(framesRendered))));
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

void StreamSourceNode::releaseDecoder(Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  if (decodingDaemon_ != nullptr) {
    // When the queue is full, advanceWithoutRender() tries again.
    (void)disposer.tryDispose(decodingDaemon_);
  }
}

void StreamSourceNode::continueFromSeek(decoding::DecodedFrameReader &reader) {
  stretcher_.reset();
  declicker_.requestRamp();
  positionChanged_.requestFlush();
  updatePosition(reader.acknowledgeSeek(), 0);
}

void StreamSourceNode::renderSilence() {
  declicker_.fadeOut(*audioBuffer_);
  // Not before the first frame: the start of the file is not a jump, and a ramp would dull it.
  if (currentTime_.load() > 0.0) {
    declicker_.requestRamp();
  }
}

void StreamSourceNode::processNode(const RenderQuantum &quantum) {
  decoding::DecodedFrameReader *reader =
      decodingDaemon_ != nullptr ? decodingDaemon_->tryGetReader() : nullptr;
  if (reader == nullptr) [[unlikely]] {
    renderSilence();
    return;
  }

  size_t startOffset = 0;
  size_t frames = 0;
  updatePlaybackInfo(quantum.startFrame, audioBuffer_, quantum.frames, startOffset, frames);

  // Not while waiting to start, paused or just stopped.
  const bool isActive = isPlaying() || isStopScheduled();

  // At rate 0 too: a seek moves the held playhead.
  if (isActive && reader->peekChunkType() == decoding::ChunkType::SEEK_START) {
    continueFromSeek(*reader);
  }

  if (!isActive || playbackRate_ == 0.0f) {
    // Takes no frames, so they play later.
    renderSilence();
  } else if (frames > 0) {
    renderFrames(*reader, startOffset, frames);
  } else {
    // Stopped on the first frame.
    audioBuffer_->zero();
  }

  handleStopScheduled();
  if (isFinished()) {
    releaseDecoder(*quantum.disposer);
  }
}

} // namespace audioapi
