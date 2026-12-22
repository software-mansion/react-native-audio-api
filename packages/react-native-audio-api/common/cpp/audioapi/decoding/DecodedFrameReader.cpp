#include <audioapi/decoding/DecodedFrameReader.h>

#include <algorithm>
#include <cassert>
#include <optional>
#include <utility>

namespace audioapi::decoding {

DecodedFrameReader::DecodedFrameReader(FrameReceiver frameReceiver)
    : frameReceiver_(std::move(frameReceiver)) {}

std::optional<ChunkType> DecodedFrameReader::peekChunkType() {
  if (!ensureCurrentChunk()) {
    return std::nullopt;
  }
  return currentChunk_.state;
}

double DecodedFrameReader::acknowledgeSeek() {
  assert(currentChunk_.state == ChunkType::SEEK_START);
  currentChunk_.state = ChunkType::CONTINUOUS;
  return currentChunk_.seekPosition;
}

ReadResult
DecodedFrameReader::read(DSPAudioBuffer &destination, size_t destinationOffset, size_t frameCount) {
  assert(destinationOffset + frameCount <= destination.getSize());
  const size_t channelCount = destination.getNumberOfChannels();

  ReadResult result;
  while (result.count < frameCount && ensureCurrentChunk()) {
    if (currentChunk_.state == ChunkType::LOOP_START) {
      result.framesBeforeLoopStart = result.count;
      currentChunk_.state = ChunkType::CONTINUOUS;
    }
    if (currentChunk_.state != ChunkType::CONTINUOUS) {
      break;
    }
    const size_t frames = std::min(frameCount - result.count, currentChunk_.size - framesRead_);
    destination.deinterleaveFrom(
        currentChunk_.interleavedBuffer.data() + framesRead_ * channelCount,
        destinationOffset + result.count,
        frames);
    framesRead_ += frames;
    result.count += frames;
  }

  return result;
}

void DecodedFrameReader::dropCurrentChunk() {
  currentChunk_.state = ChunkType::CONTINUOUS;
  currentChunk_.size = 0;
  framesRead_ = 0;
}

void DecodedFrameReader::dropQueuedChunks() {
  DecodedChunk dropped;
  while (frameReceiver_.try_receive(dropped) == spsc::ResponseStatus::SUCCESS) {}
}

bool DecodedFrameReader::isCurrentChunkConsumed() const {
  // A seek, loop start or end of stream stays at the head until it has been dealt with, even when
  // it carries no frames.
  return currentChunk_.state == ChunkType::CONTINUOUS && framesRead_ == currentChunk_.size;
}

bool DecodedFrameReader::ensureCurrentChunk() {
  if (!isCurrentChunkConsumed()) {
    return true;
  }
  if (frameReceiver_.try_receive(currentChunk_) != spsc::ResponseStatus::SUCCESS) {
    return false;
  }
  framesRead_ = 0;
  return true;
}

} // namespace audioapi::decoding
