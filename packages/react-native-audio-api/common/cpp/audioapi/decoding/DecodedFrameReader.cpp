#include <audioapi/decoding/DecodedFrameReader.h>

#include <algorithm>
#include <cassert>
#include <optional>
#include <utility>

namespace audioapi {

DecodedFrameReader::DecodedFrameReader(FrameReceiver frameReceiver)
    : frameReceiver_(std::move(frameReceiver)) {}

std::optional<StreamState> DecodedFrameReader::peekState() {
  if (!ensureCurrentChunk()) {
    return std::nullopt;
  }
  return currentChunk_.state;
}

double DecodedFrameReader::acknowledgeDiscontinuity() {
  assert(currentChunk_.state == StreamState::DISCONTINUOUS);
  currentChunk_.state = StreamState::PLAYING;
  return currentChunk_.timestamp;
}

size_t
DecodedFrameReader::read(DSPAudioBuffer &destination, size_t destinationOffset, size_t frameCount) {
  assert(destinationOffset + frameCount <= destination.getSize());
  const size_t channelCount = destination.getNumberOfChannels();

  size_t framesCopied = 0;
  while (framesCopied < frameCount && ensureCurrentChunk() &&
         currentChunk_.state == StreamState::PLAYING) {
    const size_t frames = std::min(frameCount - framesCopied, currentChunk_.size - framesRead_);
    destination.deinterleaveFrom(
        currentChunk_.interleavedBuffer.data() + framesRead_ * channelCount,
        destinationOffset + framesCopied,
        frames);
    framesRead_ += frames;
    framesCopied += frames;
  }

  return framesCopied;
}

void DecodedFrameReader::discard() {
  currentChunk_.state = StreamState::PLAYING;
  currentChunk_.size = 0;
  framesRead_ = 0;
}

void DecodedFrameReader::drainQueued() {
  DecoderData dropped;
  while (frameReceiver_.try_receive(dropped) == ResponseStatus::SUCCESS) {}
}

bool DecodedFrameReader::isCurrentChunkConsumed() const {
  // A discontinuity or an end of stream stays at the head until the caller has dealt with it,
  // even when it carries no frames.
  return currentChunk_.state == StreamState::PLAYING && framesRead_ == currentChunk_.size;
}

bool DecodedFrameReader::ensureCurrentChunk() {
  if (!isCurrentChunkConsumed()) {
    return true;
  }
  if (frameReceiver_.try_receive(currentChunk_) != ResponseStatus::SUCCESS) {
    return false;
  }
  framesRead_ = 0;
  return true;
}

} // namespace audioapi
