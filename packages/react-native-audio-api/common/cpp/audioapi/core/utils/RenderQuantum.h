#pragma once

#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/Disposer.hpp>

#include <cstddef>

namespace audioapi {

/// @brief What a context hands every node it renders: where its clock stands, how many frames
/// to produce, and where to free what the node lets go of. The clock does not move until all
/// nodes have rendered, so every node of one quantum is given the same value.
struct RenderQuantum {
  /// Position of the quantum's first frame on the context clock.
  size_t startFrame = 0;
  /// `startFrame` in seconds, the context's `currentTime` during this quantum.
  double startTime = 0.0;
  int frames = 0;
  /// The graph's disposer, which outlives every node of the graph. Whatever a node drops while
  /// rendering goes through it, so nothing is freed on the audio thread.
  utils::Disposer<DISPOSER_PAYLOAD_SIZE> *disposer = nullptr;
};

} // namespace audioapi
