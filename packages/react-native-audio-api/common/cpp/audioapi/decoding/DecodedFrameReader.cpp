#include <audioapi/decoding/DecodedFrameReader.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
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
  isAwaitingSeek_ = false;
  position_ = currentChunk_.seekPosition;
  return currentChunk_.seekPosition;
}

size_t DecodedFrameReader::read(DSPAudioBuffer &output, size_t frames) {
  assert(frames <= output.getSize());

  size_t copied = 0;
  while (copied < frames && ensureCurrentChunk()) {
    if (currentChunk_.state == ChunkType::LOOP_START) {
      // Everything before this chunk has been read, so the position is at the end of the file.
      fileDuration_ = position_;
      position_ = 0.0;
      currentChunk_.state = ChunkType::CONTINUOUS;
    }
    if (currentChunk_.state != ChunkType::CONTINUOUS) {
      break;
    }
    const size_t count = std::min(frames - copied, currentChunk_.size - framesRead_);
    output.copy(*currentChunk_.buffer, framesRead_, copied, count);
    framesRead_ += count;
    position_ += static_cast<double>(count) / output.getSampleRate();
    copied += count;
  }

  return copied;
}

double DecodedFrameReader::getPosition(double framesBack, double sampleRate) const {
  const double position = position_ - framesBack / sampleRate;
  if (position >= 0.0) {
    return position;
  }
  // More than one restart back when the file is very short.
  return fileDuration_ > 0.0 ? position + std::ceil(-position / fileDuration_) * fileDuration_
                             : 0.0;
}

void DecodedFrameReader::dropCurrentChunk() {
  currentChunk_.state = ChunkType::CONTINUOUS;
  currentChunk_.size = 0;
  framesRead_ = 0;
  isAwaitingSeek_ = true;
}

void DecodedFrameReader::dropQueuedChunks() {
  DecodedChunk dropped;
  while (frameReceiver_.try_receive(dropped) == spsc::ResponseStatus::SUCCESS) {}
}

bool DecodedFrameReader::takeRefillDue() {
  if (chunksTaken_ < FRAME_CHANNEL_CAPACITY / 2) {
    return false;
  }
  chunksTaken_ = 0;
  return true;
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
  ++chunksTaken_;
  return true;
}

} // namespace audioapi::decoding
