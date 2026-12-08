#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/RenderQuantum.h>

#include <cmath>
#include <cstddef>

namespace audioapi::test {

/// The quantum of `frames` frames that starts at the sample frame nearest `time`, as a context of
/// `sampleRate` would hand it to its nodes.
inline RenderQuantum quantumAt(double time, float sampleRate, int frames = RENDER_QUANTUM_SIZE) {
  const auto startFrame = static_cast<std::size_t>(std::llround(time * sampleRate));
  return {
      .startFrame = startFrame,
      .startTime = static_cast<double>(startFrame) / sampleRate,
      .frames = frames};
}

/// The quantum `context` renders next: `frames` frames from where its clock stands.
inline RenderQuantum nextQuantumOf(
    const BaseAudioContext &context,
    int frames = RENDER_QUANTUM_SIZE) {
  return {
      .startFrame = context.getCurrentSampleFrame(),
      .startTime = context.getCurrentTime(),
      .frames = frames,
      .disposer = context.getDisposer()};
}

} // namespace audioapi::test
