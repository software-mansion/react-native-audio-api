#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioFileSourceNode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/utils/AudioBuffer.hpp>

#include <audioapi/decoding/DecodedFrameReader.h>
#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/SeekDecoderDaemon.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/utils/SpscChannel.hpp>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <memory>
#include <utility>

namespace audioapi {

namespace {

/// @brief Picks the source @p options describe: a remote URL, else a local file, else encoded
/// bytes. Takes the chosen fields out of @p options.
decoding::DecoderSource makeDecoderSource(AudioFileSourceOptions &options, int sampleRate) {
  // In release builds the empty memory source fails to open, so the node renders silence.
  assert(
      (!options.sourceUrl.empty() || !options.filePath.empty() || !options.data.empty()) &&
      "AudioFileSourceNode requires a file path, remote URL, or memory data to initialize");

  if (!options.sourceUrl.empty()) {
    return decoding::RemoteUrlSource{
        .url = std::move(options.sourceUrl),
        .httpHeaders = std::move(options.httpHeaders),
        .sampleRate = sampleRate};
  }
  if (!options.filePath.empty()) {
    return decoding::LocalFileSource{.path = std::move(options.filePath), .sampleRate = sampleRate};
  }
  return decoding::EncodedMemorySource{.data = std::move(options.data), .sampleRate = sampleRate};
}

} // namespace

AudioFileSourceNode::AudioFileSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    AudioFileSourceOptions &options)
    : AudioScheduledSourceNode(context, options),
      volume_(options.volume),
      playbackRate_(options.playbackRate),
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
  initDecoder(context, options);
}

void AudioFileSourceNode::advancePosition(int framesPlayed) {
  const double delta = static_cast<double>(framesPlayed) / sampleRate_;
  const double position = currentTime_.fetch_add(delta) + delta;
  positionChanged_.advance(framesPlayed, position);
}

void AudioFileSourceNode::assignOnPositionChangedCallbackId(uint64_t callbackId) {
  positionChanged_.assignCallbackId(callbackId);
}

void AudioFileSourceNode::assignOnBufferingStateChangeCallbackId(uint64_t callbackId) {
  bufferingStateDispatcher_.assignCallbackId(callbackId);
}

void AudioFileSourceNode::initDecoder(
    const std::shared_ptr<BaseAudioContext> &context,
    AudioFileSourceOptions &options) {
  auto [frameSender, frameReceiver] =
      channels::spsc::channel<DecoderData, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>(
          FRAME_CHANNEL_CAPACITY);
  auto sharedFrameReceiver = std::make_shared<FrameReceiver>(std::move(frameReceiver));
  frameReader_ = std::make_unique<DecodedFrameReader>(sharedFrameReceiver);

  seekDecoderDaemon_ = std::make_unique<SeekDecoderDaemon>(
      SeekDecoderDaemonOptions{
          .source = makeDecoderSource(options, static_cast<int>(context->getSampleRate())),
          .contextSampleRate = context->getSampleRate(),
          .loop = options.loop},
      std::move(frameSender),
      std::move(sharedFrameReceiver));

  if (!seekDecoderDaemon_->isOpen()) {
    return;
  }

  const DecodedStreamInfo &info = seekDecoderDaemon_->info();
  outputChannelNumber_ = info.channelCount;
  sampleRate_ = info.sampleRate;
  duration_ = info.duration;
  isHlsStreaming_ = info.isHlsStreaming;

  audioBuffer_ = std::make_shared<DSPAudioBuffer>(
      static_cast<size_t>(RENDER_QUANTUM_SIZE), outputChannelNumber_, context->getSampleRate());
  wsolaStretcher_.configure(
      static_cast<size_t>(outputChannelNumber_), static_cast<float>(sampleRate_));
  // Worst case of accumulateStretchInput: one quantum at the maximum rate plus a full WSOLA warm-up.
  const auto maxRateQuantumFrames = static_cast<size_t>(
      std::ceil(WsolaTimeStretcher::MAX_PLAYBACK_RATE * static_cast<float>(RENDER_QUANTUM_SIZE)));
  playbackRateBuffer_ = DSPAudioBuffer(
      maxRateQuantumFrames + wsolaStretcher_.getRequiredInputFrames(),
      outputChannelNumber_,
      context->getSampleRate());
}

void AudioFileSourceNode::setPlaybackRate(float v) {
  if (!std::isfinite(v) || v < 0.0f || v > WsolaTimeStretcher::MAX_PLAYBACK_RATE) {
    return;
  }

  playbackRate_ = v;
  updateDecoderIdle();
}

void AudioFileSourceNode::updateDecoderIdle() {
  if (seekDecoderDaemon_ == nullptr) {
    return;
  }
  seekDecoderDaemon_->setIdle(decoderPaused_ || playbackRate_ == 0.0f);
}

void AudioFileSourceNode::setPreservesPitch(bool v) {
  if (preservesPitch_ == v) {
    return;
  }

  preservesPitch_ = v;
}

AudioFileSourceNode::FillMode AudioFileSourceNode::updateFillMode() {
  FillMode mode = FillMode::Passthrough;
  if (!preservesPitch_) {
    mode = FillMode::Resample;
  } else if (playbackRate_ != 1.0f) {
    mode = FillMode::Wsola;
  }

  if (mode != lastFillMode_) {
    resetRateConversion();
    lastFillMode_ = mode;
    modeTransitionPending_ = true;
  }

  return mode;
}

void AudioFileSourceNode::rampFromLastOutputFrame(DSPAudioBuffer &buffer) {
  const size_t frames = buffer.getSize();
  const size_t channels = std::min(buffer.getNumberOfChannels(), lastOutputFrame_.size());
  for (size_t ch = 0; ch < channels; ++ch) {
    float *data = buffer.getChannel(ch)->begin();
    const float start = lastOutputFrame_[ch];
    for (size_t frame = 0; frame < frames; ++frame) {
      const float mix = static_cast<float>(frame + 1) / static_cast<float>(frames);
      data[frame] = start + (data[frame] - start) * mix;
    }
  }
}

void AudioFileSourceNode::applyVolume() {
  if (volume_ != 1.0f) {
    audioBuffer_->scale(volume_);
  }
}

void AudioFileSourceNode::captureLastOutputFrame() {
  const size_t lastFrame = audioBuffer_->getSize() - 1;
  const size_t channels = std::min(audioBuffer_->getNumberOfChannels(), lastOutputFrame_.size());
  for (size_t ch = 0; ch < channels; ++ch) {
    lastOutputFrame_[ch] = audioBuffer_->getChannel(ch)->begin()[lastFrame];
  }
}

void AudioFileSourceNode::handleEndOfStreamPlayback(int framesToProcess) {
  const auto frames = static_cast<size_t>(framesToProcess);
  audioBuffer_->zero();

  // Play out any audio still buffered inside the time-stretcher. While it keeps
  // filling whole quanta we are still mid-tail, so keep draining on the next call.
  const size_t drained = lastFillMode_ == FillMode::Wsola
      ? wsolaStretcher_.drainOutput(*audioBuffer_, frames, playbackRate_)
      : 0;
  if (drained > 0) {
    // A partial tail holds its last sample to the end of the quantum, so the fade below starts on
    // the next call from where the audio stopped instead of dropping what was drained.
    for (size_t ch = 0; ch < audioBuffer_->getNumberOfChannels(); ++ch) {
      float *data = audioBuffer_->getChannel(ch)->begin();
      std::fill(data + drained, data + frames, data[drained - 1]);
    }
    applyVolume();
    captureLastOutputFrame();
    return;
  }

  // The tail has run out. Fade the whole final quantum from the last rendered
  // sample down to silence (a full render quantum ~2.7ms ramp) so the stop is
  // inaudible. A short partial-tail fade is too abrupt and clicks, so we always
  // ramp across the full quantum starting from lastOutputFrame_.
  audioBuffer_->zero();
  rampFromLastOutputFrame(*audioBuffer_);
  captureLastOutputFrame();
  resetRateConversion();
  endOfStreamPhase_ = EndOfStreamPhase::StopPending;
}

void AudioFileSourceNode::start(double when) {
  AudioScheduledSourceNode::start(when);
  endOfStreamPhase_ = EndOfStreamPhase::None;
  positionChanged_.requestFlush();
  decoderPaused_ = false;
  updateDecoderIdle();
}

void AudioFileSourceNode::pause() {
  AudioScheduledSourceNode::pause();
  decoderPaused_ = true;
  updateDecoderIdle();
  // A deliberate pause is not a stall — don't leave a stale "buffering" state
  // observed by JS once processNode() stops decoding below.
  bufferingStateDispatcher_.reset();
}

void AudioFileSourceNode::disable() {
  if (seekDecoderDaemon_ != nullptr) {
    seekDecoderDaemon_->requestStop();
  }

  endOfStreamPhase_ = EndOfStreamPhase::None;
  bufferingStateDispatcher_.reset();

  AudioScheduledSourceNode::disable();
}

void AudioFileSourceNode::seekToTime(double seconds) {
  if (seekDecoderDaemon_ == nullptr) {
    return;
  }
  endOfStreamPhase_ = EndOfStreamPhase::None;
  seekDecoderDaemon_->requestSeek(seconds);
}

void AudioFileSourceNode::advanceWithoutRender(const RenderQuantum &quantum) {
  AudioScheduledSourceNode::advanceWithoutRender(quantum);
  if (isFinished()) {
    releaseDecoder(*quantum.disposer);
  }
}

void AudioFileSourceNode::releaseDecoder(utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  if (seekDecoderDaemon_ != nullptr) {
    disposer.dispose(std::move(seekDecoderDaemon_));
  }
  if (frameReader_ != nullptr) {
    disposer.dispose(std::move(frameReader_));
  }
}

size_t AudioFileSourceNode::renderWithWsolaPitchPreservation(int framesToProcess) {
  const auto requestedInputFrames =
      static_cast<size_t>(std::ceil(playbackRate_ * static_cast<float>(framesToProcess)));
  const size_t bufferedInputFrames = wsolaStretcher_.getBufferedInputFrames();
  const size_t requiredInputFrames = wsolaStretcher_.getRequiredInputFrames();
  const size_t warmupFramesNeeded =
      bufferedInputFrames < requiredInputFrames ? requiredInputFrames - bufferedInputFrames : 0;
  const size_t inputFrames = accumulateStretchInput(requestedInputFrames + warmupFramesNeeded);
  // Called even without new input: the stretcher may still hold output from earlier quanta.
  wsolaStretcher_.process(
      playbackRateBuffer_,
      inputFrames,
      *audioBuffer_,
      static_cast<size_t>(framesToProcess),
      playbackRate_);

  return std::min(inputFrames, requestedInputFrames);
}

size_t AudioFileSourceNode::accumulateStretchInput(size_t framesNeeded, size_t writeOffset) {
  const size_t capacity = playbackRateBuffer_.getSize() - writeOffset;
  playbackRateBuffer_.zero(writeOffset, capacity);

  const size_t appendedFrames =
      frameReader_->read(playbackRateBuffer_, writeOffset, std::min(framesNeeded, capacity));
  return appendedFrames;
}

size_t AudioFileSourceNode::renderPassthrough(int framesToProcess) {
  const auto outputFrames = static_cast<size_t>(framesToProcess);
  const size_t framesRead = frameReader_->read(*audioBuffer_, 0, outputFrames);
  audioBuffer_->zero(framesRead, outputFrames - framesRead);
  return framesRead;
}

size_t AudioFileSourceNode::renderWithoutPitchPreservation(int framesToProcess) {
  const auto outputFrames = static_cast<size_t>(framesToProcess);
  const auto rate = static_cast<double>(playbackRate_);
  const double startPosition = resamplePosition_;
  const double lastPosition = startPosition + rate * static_cast<double>(outputFrames - 1);
  // The last output interpolates frames floor(lastPosition) and floor(lastPosition) + 1; the
  // first RESAMPLE_HISTORY_FRAMES of them are carried over from the previous quantum.
  const size_t framesNeeded = static_cast<size_t>(lastPosition) + 2 - RESAMPLE_HISTORY_FRAMES;

  const auto channels = static_cast<size_t>(outputChannelNumber_);
  for (size_t ch = 0; ch < channels; ++ch) {
    std::ranges::copy(resampleHistory_[ch], playbackRateBuffer_.getChannel(ch)->begin());
  }

  const size_t inputFrames = accumulateStretchInput(framesNeeded, RESAMPLE_HISTORY_FRAMES);
  if (inputFrames == 0 && framesNeeded > 0) {
    audioBuffer_->zero();
    return 0;
  }

  const size_t bufferedFrames = RESAMPLE_HISTORY_FRAMES + inputFrames;
  for (size_t ch = 0; ch < channels; ++ch) {
    const auto input = playbackRateBuffer_.getChannel(ch)->span().first(bufferedFrames);
    float *output = audioBuffer_->getChannel(ch)->begin();

    for (size_t frame = 0; frame < outputFrames; ++frame) {
      const double position = startPosition + rate * static_cast<double>(frame);
      const auto index = static_cast<size_t>(position);
      // Short only when the decoder ran dry (end of stream, a seek landing): hold the last frame.
      output[frame] = index + 1 < bufferedFrames
          ? dsp::linearInterpolate(
                input, index, index + 1, static_cast<float>(position - static_cast<double>(index)))
          : input[bufferedFrames - 1];
    }

    std::ranges::copy(input.last(RESAMPLE_HISTORY_FRAMES), resampleHistory_[ch].begin());
  }

  // Slide by the frames taken this quantum. Capped so a starved quantum cannot push the next one
  // past what the buffer holds.
  resamplePosition_ = std::min(
      startPosition + rate * static_cast<double>(outputFrames) - static_cast<double>(inputFrames),
      1.0 + rate);
  audioBuffer_->zero(outputFrames, audioBuffer_->getSize() - outputFrames);

  return inputFrames;
}

void AudioFileSourceNode::continueFromDiscontinuity() {
  currentTime_.store(frameReader_->acknowledgeDiscontinuity(), std::memory_order_release);
  resetRateConversion();
  positionChanged_.requestFlush();
}

void AudioFileSourceNode::resetRateConversion() {
  wsolaStretcher_.reset();
  resamplePosition_ = RESAMPLE_HISTORY_FRAMES;
}

bool AudioFileSourceNode::renderPreflight(int framesToProcess) {
  if (endOfStreamPhase_ == EndOfStreamPhase::StopPending) {
    endOfStreamPhase_ = EndOfStreamPhase::None;
    playbackState_ = PlaybackState::STOP_SCHEDULED;
    handleStopScheduled();
    audioBuffer_->zero();
    return true;
  }

  if (endOfStreamPhase_ == EndOfStreamPhase::Draining) {
    handleEndOfStreamPlayback(framesToProcess);
    return true;
  }

  if (seekDecoderDaemon_ == nullptr || seekDecoderDaemon_->isSeekPending()) {
    audioBuffer_->zero();
    return true;
  }

  // Only a seek that landed drops what is left of the chunk being read; after a rejected one
  // playback continues from where it was.
  if (seekDecoderDaemon_->takeLandedSeek()) {
    frameReader_->discard();
  }

  return false;
}

void AudioFileSourceNode::renderHeldPlayhead() {
  audioBuffer_->zero();
  rampFromLastOutputFrame(*audioBuffer_);
  captureLastOutputFrame();
  // Fades the audio back in once the rate is nonzero again.
  modeTransitionPending_ = true;

  if (isStopScheduled()) {
    handleStopScheduled();
  }
}

void AudioFileSourceNode::processNode(const RenderQuantum &quantum) {
  render(quantum);
  if (isFinished()) {
    releaseDecoder(*quantum.disposer);
  }
}

void AudioFileSourceNode::render(const RenderQuantum &quantum) {
  const int framesToProcess = quantum.frames;
  if (renderPreflight(framesToProcess)) {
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
    if (frameReader_->peekState() == StreamState::DISCONTINUOUS) {
      continueFromDiscontinuity();
      advancePosition(0);
    }
    renderHeldPlayhead();
    return;
  }

  if (startOffset > 0) {
    audioBuffer_->zero(0, startOffset);
  }

  const auto streamState = frameReader_->peekState();
  bufferingStateDispatcher_.advance(/* hasData */ streamState.has_value(), framesToProcess);
  if (!streamState.has_value()) {
    audioBuffer_->zero();
    return;
  }

  if (*streamState == StreamState::END_OF_STREAM) {
    currentTime_.store(duration_, std::memory_order_release);
    advancePosition(0);

    endOfStreamPhase_ = EndOfStreamPhase::Draining;
    handleEndOfStreamPlayback(framesToProcess);
    return;
  }

  if (*streamState == StreamState::DISCONTINUOUS) {
    continueFromDiscontinuity();
  }

  size_t sourceFramesConsumed = 0;
  switch (updateFillMode()) {
    case FillMode::Passthrough:
      sourceFramesConsumed = renderPassthrough(framesToProcess);
      break;
    case FillMode::Resample:
      sourceFramesConsumed = renderWithoutPitchPreservation(framesToProcess);
      break;
    case FillMode::Wsola:
      sourceFramesConsumed = renderWithWsolaPitchPreservation(framesToProcess);
      break;
  }
  applyVolume();

  if (std::exchange(modeTransitionPending_, false)) {
    rampFromLastOutputFrame(*audioBuffer_);
  }
  captureLastOutputFrame();

  advancePosition(static_cast<int>(sourceFramesConsumed));

  if (isStopScheduled()) {
    handleStopScheduled();
  }
}

} // namespace audioapi
