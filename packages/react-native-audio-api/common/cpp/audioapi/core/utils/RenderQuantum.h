#pragma once

#include <cstddef>

namespace audioapi {

/// @brief What a context hands every node it renders: where its clock stands and how many frames
/// to produce. The clock does not move until all nodes have rendered, so every node of one
/// quantum is given the same value.
struct RenderQuantum {
  /// Position of the quantum's first frame on the context clock.
  size_t startFrame = 0;
  /// `startFrame` in seconds, the context's `currentTime` during this quantum.
  double startTime = 0.0;
  int frames = 0;
};

} // namespace audioapi
