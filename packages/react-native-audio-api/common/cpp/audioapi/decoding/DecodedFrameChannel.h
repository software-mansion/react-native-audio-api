#pragma once

#include <audioapi/core/utils/Constants.h>
#include <audioapi/utils/SpscChannel.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

using namespace audioapi::channels::spsc;

enum class ChunkType : std::uint8_t { CONTINUOUS, DISCONTINUOUS, END_OF_STREAM };

struct DecodedChunk {
  /// Fixed inline storage — no heap alloc/free when chunks cross the SPSC channel to the audio
  /// thread. Sized for one decode pull (independent of playback rate; WSOLA consumes at rate).
  static constexpr size_t MAX_FRAMES = audioapi::RENDER_QUANTUM_SIZE;
  static constexpr size_t INTERLEAVED_BUFFER_CAPACITY =
      MAX_FRAMES * static_cast<size_t>(audioapi::MAX_CHANNEL_COUNT);

  std::array<float, INTERLEAVED_BUFFER_CAPACITY> interleavedBuffer{};
  size_t size{};
  double timestamp{0.0};
  ChunkType state{ChunkType::CONTINUOUS};
};

inline constexpr auto FRAME_OVERFLOW_STRATEGY = OverflowStrategy::WAIT_ON_FULL;
inline constexpr auto FRAME_WAIT_STRATEGY = WaitStrategy::ATOMIC_WAIT;
inline constexpr auto FRAME_CHANNEL_CAPACITY = 64;

using FrameSender = Sender<DecodedChunk, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;
using FrameReceiver = Receiver<DecodedChunk, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;
