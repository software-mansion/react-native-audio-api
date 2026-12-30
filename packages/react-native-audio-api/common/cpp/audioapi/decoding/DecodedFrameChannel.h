#pragma once

#include <audioapi/audiodata/AudioBufferPool.hpp>
#include <audioapi/utils/concurrency/SpscChannel.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>

namespace audioapi::decoding {

enum class ChunkType : std::uint8_t {
  CONTINUOUS,
  /// First chunk after a seek: its frames do not follow the ones before it.
  SEEK_START,
  /// First chunk after a loop restart: played straight on from the end of the file.
  LOOP_START,
  END_OF_STREAM,
};

struct DecodedChunk {
  /// From the daemon's pool, so nothing is copied, allocated or freed when a chunk crosses to the
  /// audio thread, and dropping it there gives the buffer back.
  AudioBufferLease buffer;
  /// In frames.
  size_t size{};
  /// Stream position, in seconds, of the first frame. Only meaningful on a SEEK_START chunk.
  double seekPosition{0.0};
  ChunkType state{ChunkType::CONTINUOUS};
};

/// Decoding in larger pieces costs less, and lets the daemon sleep longer.
inline constexpr size_t FRAMES_PER_CHUNK = 4096;

inline constexpr auto FRAME_OVERFLOW_STRATEGY = spsc::OverflowStrategy::WAIT_ON_FULL;
inline constexpr auto FRAME_WAIT_STRATEGY = spsc::WaitStrategy::ATOMIC_WAIT;
/// A chunk ends with the file, so a looping one that is shorter fits only 7 times. That has to last
/// for an I/O buffer, or the loop gets gaps: at rate 1 the file must be longer than 12 ms for the
/// largest buffer (4096 frames), and longer in proportion at higher rates.
inline constexpr size_t FRAME_CHANNEL_CAPACITY = 8;
static_assert(std::has_single_bit(FRAME_CHANNEL_CAPACITY));

using FrameSender = spsc::Sender<DecodedChunk, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;
using FrameReceiver = spsc::Receiver<DecodedChunk, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;

} // namespace audioapi::decoding
