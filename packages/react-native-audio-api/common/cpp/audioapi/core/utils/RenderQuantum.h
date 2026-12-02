#pragma once

#include <cstddef>

namespace audioapi {

class BaseAudioContext;

/// @brief What the render of one quantum hands every node and param it processes.
///
/// `context` is borrowed for the call and never owned: a context renders only its own graph, and
/// its destructor waits for every render to return, so it is alive for the whole render. Owning it
/// on the audio thread instead could make that thread its last owner, and the destructor would then
/// wait for the render it runs in.
/// @note Audio thread only. Built once per quantum by `BaseAudioContext::processGraph`.
struct RenderQuantum {
  /// Never null.
  BaseAudioContext *context;
  /// Context time at the quantum's first frame.
  double time;
  /// The quantum's first frame.
  std::size_t sampleFrame;
  float sampleRate;
  /// Frames rendered in this quantum, at most `RENDER_QUANTUM_SIZE`.
  int framesToProcess;
};

} // namespace audioapi
