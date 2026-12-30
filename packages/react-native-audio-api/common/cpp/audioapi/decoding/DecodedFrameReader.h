#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/decoding/DecodedFrameChannel.h>
#include <audioapi/dsp/FrameReader.h>

#include <cstddef>
#include <optional>

namespace audioapi {
class StreamSourceNodeTest;
} // namespace audioapi

namespace audioapi::decoding {

/// @brief Audio-thread end of the decoder pipeline: presents the chunks DecodingDaemon sends
/// as one continuous stream of frames.
/// @note Not thread safe. DecodingDaemon::tryGetReader() decides when the audio thread may use it.
class DecodedFrameReader : public dsp::FrameReader {
  friend class audioapi::StreamSourceNodeTest;

 public:
  explicit DecodedFrameReader(FrameReceiver frameReceiver);

  /// @brief State of the chunk the next read starts in, taking one from the daemon when the
  /// previous one is fully read.
  /// @return @c std::nullopt when the daemon has nothing decoded yet.
  [[nodiscard]] std::optional<ChunkType> peekChunkType();

  /// @brief Makes the frames of the seek's first chunk, waiting at the head, readable. Until then
  /// reads stop in front of it, so frames from before and after a seek never mix.
  /// @return Stream position, in seconds, the chunk starts at.
  /// @note Only valid when peekChunkType() returned ChunkType::SEEK_START.
  double acknowledgeSeek();

  /// @brief Copies the next frames to the start of @p output, taking further chunks from the daemon
  /// as needed. Reads straight through loop restarts.
  /// @param output Planar buffer with the stream's channel count.
  /// @return Frames copied. Fewer than requested when the daemon has nothing more decoded, or
  /// when the next chunk is an unacknowledged seek or the end of the stream.
  size_t read(DSPAudioBuffer &output, size_t frames) override;

  [[nodiscard]] bool hasEnded() const override {
    return currentChunk_.state == ChunkType::END_OF_STREAM;
  }

  /// @brief Whether a seek succeeded and its first chunk was not acknowledged yet. What was read
  /// before is then out of date, even when nothing else is there to play.
  [[nodiscard]] bool isAwaitingSeek() const {
    return isAwaitingSeek_;
  }

  /// @param framesBack Counted from the next frame to read, so from what was read last. Can go back
  /// over loop restarts.
  /// @return Stream position in seconds.
  [[nodiscard]] double getPosition(double framesBack, double sampleRate) const;

  /// @brief Drops the frames not read yet from the current chunk, and an end of stream or
  /// seek waiting at the head, because of a seek. Chunks still queued by the daemon are kept.
  void dropCurrentChunk();

  /// @brief Drops the chunks still queued by the daemon, keeping the current one.
  void dropQueuedChunks();

  /// @brief Whether half the channel was read since this last returned true, so that the daemon,
  /// which sleeps when the channel is full, has to be woken.
  [[nodiscard]] bool takeRefillDue();

 private:
  [[nodiscard]] bool isCurrentChunkConsumed() const;

  /// @brief Replaces a consumed chunk with the next one from the daemon.
  /// @return false when the current chunk is consumed and the daemon has no other ready.
  bool ensureCurrentChunk();

  FrameReceiver frameReceiver_;
  DecodedChunk currentChunk_;
  size_t framesRead_ = 0;
  size_t chunksTaken_ = 0;
  bool isAwaitingSeek_ = false;

  /// In seconds, of the next frame to read.
  double position_ = 0.0;
  /// In seconds, measured at the last loop restart: what a file says about itself can be inexact.
  double fileDuration_ = 0.0;
};

} // namespace audioapi::decoding
