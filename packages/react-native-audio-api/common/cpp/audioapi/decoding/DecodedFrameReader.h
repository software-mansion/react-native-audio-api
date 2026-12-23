#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/decoding/DecodedFrameChannel.h>

#include <cstddef>
#include <optional>

namespace audioapi {
class StreamSourceNodeTest;
} // namespace audioapi

namespace audioapi::decoding {

/// @brief Outcome of DecodedFrameReader::read().
struct ReadResult {
  size_t count = 0;
  /// Set when the read ran through a loop restart: how many of the frames come before it. The last
  /// restart counts if a short file restarted several times.
  std::optional<size_t> framesBeforeLoopStart;
};

/// @brief Audio-thread end of the decoder pipeline: presents the chunks DecodingDaemon sends
/// as one continuous stream of frames.
/// @note Not thread safe. DecodingDaemon::tryGetReader() decides when the audio thread may use it.
class DecodedFrameReader {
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

  /// @brief Copies up to @p frameCount frames into @p destination starting at
  /// @p destinationOffset, taking further chunks from the daemon as needed. Reads straight
  /// through loop restarts.
  /// @param destination Planar buffer with the stream's channel count.
  /// @return Frames copied. Fewer than requested when the daemon has nothing more decoded, or
  /// when the next chunk is an unacknowledged seek or the end of the stream.
  ReadResult read(DSPAudioBuffer &destination, size_t destinationOffset, size_t frameCount);

  /// @brief Drops the frames not read yet from the current chunk, and an end of stream or
  /// seek waiting at the head. Chunks still queued by the daemon are kept.
  void dropCurrentChunk();

  /// @brief Drops the chunks still queued by the daemon, keeping the current one.
  void dropQueuedChunks();

 private:
  [[nodiscard]] bool isCurrentChunkConsumed() const;

  /// @brief Replaces a consumed chunk with the next one from the daemon.
  /// @return false when the current chunk is consumed and the daemon has no other ready.
  bool ensureCurrentChunk();

  FrameReceiver frameReceiver_;
  DecodedChunk currentChunk_;
  size_t framesRead_ = 0;
};

} // namespace audioapi::decoding
