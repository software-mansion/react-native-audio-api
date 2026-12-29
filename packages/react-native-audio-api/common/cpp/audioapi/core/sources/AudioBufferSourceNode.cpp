#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/sources/AudioBufferSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/events/EventDispatcher.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <audioapi/core/sources/buffer/SingleBufferProcessor.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <utility>

namespace audioapi {

AudioBufferSourceNode::AudioBufferSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const AudioBufferSourceOptions &options)
    : AudioBufferBaseSourceNode(context, options),
      loop_(options.loop),
      loopStart_(options.loopStart),
      loopEnd_(options.loopEnd),
      onLoopEndedEvent_(context->getEventDispatcher(), context->getAudioEventProducer()) {
  processor_ = std::make_unique<SingleBufferProcessor>([this] { ++unheardLoops_; });
  processor_->setLoop(loop_);
}

void AudioBufferSourceNode::setLoop(bool loop) {
  rereadAhead();
  loop_ = loop;
  processor_->setLoop(loop_);
}

void AudioBufferSourceNode::setLoopStart(double loopStart) {
  rereadAhead();
  loopStart_ = loopStart;
}

void AudioBufferSourceNode::setLoopEnd(double loopEnd) {
  rereadAhead();
  loopEnd_ = loopEnd;
}

void AudioBufferSourceNode::rereadAhead() {
  if (buffer_ == nullptr) {
    return;
  }
  const auto frames = static_cast<double>(dropReadAhead());
  const auto [position, loops] = pointBeforeRead(frames);
  vReadIndex_ = position;
  unheardLoops_ -= loops;
  processor_->refundFrameBudget(frames * buffer_->getSampleRate() / getSampleRate());
}

AudioBufferSourceNode::PlaybackPoint AudioBufferSourceNode::pointBeforeRead(
    double contextFrames) const {
  const float sampleRate = buffer_->getSampleRate();
  const double position = vReadIndex_ - contextFrames * sampleRate / getSampleRate();
  const double startFrame = std::floor(getVirtualStartFrame(sampleRate));
  const double loopLength = std::floor(getVirtualEndFrame(sampleRate)) - startFrame;
  if (position >= startFrame || loopLength <= 0) {
    return {.position = position, .loops = 0};
  }
  // Before the first wrap, playback can also have started ahead of the loop.
  const int loops = static_cast<int>(std::min(
      static_cast<double>(unheardLoops_), std::ceil((startFrame - position) / loopLength)));
  return {.position = position + loops * loopLength, .loops = loops};
}

void AudioBufferSourceNode::setBuffer(
    const std::shared_ptr<AudioBuffer> &buffer,
    const std::shared_ptr<DSPAudioBuffer> &audioBuffer,
    Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  if (isFinished()) {
    return;
  }

  processor_->setBuffer(buffer);

  if (buffer_ != nullptr) {
    disposer.dispose(std::move(buffer_));
  }

  if (audioBuffer_ != nullptr) {
    disposer.dispose(std::move(audioBuffer_));
  }

  buffer_ = buffer;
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
  if (buffer_ == nullptr || !startAwaitingBuffer_) {
    return;
  }
  const auto [offset, duration] = *std::exchange(startAwaitingBuffer_, std::nullopt);
  const auto sampleRate = buffer_->getSampleRate();

  // Past the (effective) loop end, or past the buffer when not looping, playback starts
  // at that boundary instead.
  const double startOffset = std::min(offset, getVirtualEndFrame(sampleRate) / sampleRate);
  vReadIndex_ = dsp::timeToFractionalFrames(startOffset, sampleRate);

  if (duration) {
    // Spec: `duration` counts buffer content, not context time.
    processor_->setFrameBudget(dsp::timeToFractionalFrames(*duration, sampleRate));
  }
}

void AudioBufferSourceNode::disposeSpentBuffers(Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  if (!isFinished() || buffer_ == nullptr) {
    return;
  }

  processor_->setBuffer(nullptr);
  disposer.dispose(std::move(buffer_));
}

void AudioBufferSourceNode::assignOnLoopEndedCallbackId(uint64_t callbackId) {
  onLoopEndedEvent_.assignCallbackId(callbackId);
}

double AudioBufferSourceNode::getCurrentPosition() const {
  const double position = pointBeforeRead(getStretcherHeldFrames()).position;
  return dsp::sampleFrameToTime(
      static_cast<int>(std::max(position, 0.0)), buffer_->getSampleRate());
}

void AudioBufferSourceNode::onQuantumPlayed() {
  const int stillUnheard = pointBeforeRead(getStretcherHeldFrames()).loops;
  for (; unheardLoops_ > stillUnheard; --unheardLoops_) {
    onLoopEndedEvent_.dispatchEmptyFromAudioThread();
  }
}

/**
 * Helper functions
 */

bool AudioBufferSourceNode::isEmpty() const {
  return buffer_ == nullptr;
}

BufferProcessorBase &AudioBufferSourceNode::prepareBufferProcessor(float playbackRate) {
  const float bufferSampleRate = buffer_->getSampleRate();
  const double startFrame = getVirtualStartFrame(bufferSampleRate);
  const double endFrame = getVirtualEndFrame(bufferSampleRate);

  // start(when, offset=duration) sets vReadIndex_ to endFrame, so clamp it
  if (playbackRate < 0 && vReadIndex_ >= endFrame && endFrame > startFrame) {
    vReadIndex_ = endFrame - 1.0;
  }

  processor_->setEndFrame(static_cast<size_t>(endFrame));
  processor_->setStartFrame(static_cast<size_t>(startFrame));
  return *processor_;
}

void AudioBufferSourceNode::onBufferProcessed() {
  if (processor_->atBoundary() && processor_->shouldStop()) {
    playbackState_ = PlaybackState::STOP_SCHEDULED;
  }
}

double AudioBufferSourceNode::getVirtualStartFrame(float sampleRate) const {
  auto loopStartFrame = dsp::timeToFractionalFrames(loopStart_, sampleRate);
  return loop_ && loopStartFrame >= 0 && loopStart_ < loopEnd_ ? loopStartFrame : 0.0;
}

double AudioBufferSourceNode::getVirtualEndFrame(float sampleRate) const {
  auto inputBufferLength = static_cast<double>(buffer_->getSize());
  auto loopEndFrame = dsp::timeToFractionalFrames(loopEnd_, sampleRate);

  return loop_ && loopEndFrame > 0 && loopStart_ < loopEnd_
      ? std::min(loopEndFrame, inputBufferLength)
      : inputBufferLength;
}

} // namespace audioapi
