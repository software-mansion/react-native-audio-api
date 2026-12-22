#pragma once

#include <audioapi/core/utils/Constants.h>
#include <audioapi/utils/concurrency/SpscChannel.hpp>

#include <array>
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
  /// Fixed inline storage — no heap alloc/free when chunks cross the SPSC channel to the audio
  /// thread. Sized for one decode pull (independent of playback rate; WSOLA consumes at rate).
  static constexpr size_t MAX_FRAMES = RENDER_QUANTUM_SIZE;
  static constexpr size_t INTERLEAVED_BUFFER_CAPACITY =
      MAX_FRAMES * static_cast<size_t>(MAX_CHANNEL_COUNT);

  std::array<float, INTERLEAVED_BUFFER_CAPACITY> interleavedBuffer{};
  size_t size{};
  /// Stream position, in seconds, of the first frame. Only meaningful on a SEEK_START chunk.
  double seekPosition{0.0};
  ChunkType state{ChunkType::CONTINUOUS};
};

inline constexpr auto FRAME_OVERFLOW_STRATEGY = spsc::OverflowStrategy::WAIT_ON_FULL;
inline constexpr auto FRAME_WAIT_STRATEGY = spsc::WaitStrategy::ATOMIC_WAIT;
inline constexpr auto FRAME_CHANNEL_CAPACITY = 64;

using FrameSender = spsc::Sender<DecodedChunk, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;
using FrameReceiver = spsc::Receiver<DecodedChunk, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;

} // namespace audioapi::decoding
