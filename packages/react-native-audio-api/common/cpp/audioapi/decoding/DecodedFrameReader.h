#pragma once

#include <audioapi/decoding/SeekDecoderDaemon.h>
#include <audioapi/utils/AudioBuffer.hpp>

#include <cstddef>
#include <memory>
#include <optional>

namespace audioapi {

/// @brief Audio-thread end of the decoder pipeline: presents the chunks SeekDecoderDaemon sends
/// as one continuous stream of frames.
/// @note Audio thread only. Must not be used while SeekDecoderDaemon::isSeekPending(), because
/// the daemon then drains the same receiver from its own thread.
class DecodedFrameReader {
 public:
  explicit DecodedFrameReader(std::shared_ptr<FrameReceiver> frameReceiver);

  /// @brief State of the chunk the next read starts in, taking one from the daemon when the
  /// previous one is fully read.
  /// @return @c std::nullopt when the daemon has nothing decoded yet.
  [[nodiscard]] std::optional<StreamState> peekState();

  /// @brief Makes the frames of the discontinuous chunk at the head readable. Until then reads
  /// stop in front of it, so frames from before and after a seek or loop restart never mix.
  /// @return Stream position, in seconds, the chunk starts at.
  /// @note Only valid when peekState() returned StreamState::DISCONTINUOUS.
  double acknowledgeDiscontinuity();

  /// @brief Copies up to @p frameCount frames into @p destination starting at
  /// @p destinationOffset, taking further chunks from the daemon as needed.
  /// @param destination Planar buffer with the stream's channel count.
  /// @return Frames copied. Fewer than requested when the daemon has nothing more decoded, or
  /// when the next chunk is an unacknowledged discontinuity or the end of the stream.
  size_t read(DSPAudioBuffer &destination, size_t destinationOffset, size_t frameCount);

  /// @brief Drops the frames not read yet from the current chunk, and an end of stream or
  /// discontinuity waiting at the head. Chunks still queued by the daemon are kept.
  void discard();

 private:
  [[nodiscard]] bool isCurrentChunkConsumed() const;

  /// @brief Replaces a consumed chunk with the next one from the daemon.
  /// @return false when the current chunk is consumed and the daemon has no other ready.
  bool ensureCurrentChunk();

  std::shared_ptr<FrameReceiver> frameReceiver_;
  DecoderData currentChunk_;
  size_t framesRead_ = 0;
};

} // namespace audioapi
