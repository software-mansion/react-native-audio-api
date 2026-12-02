#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/RenderQuantum.h>

#include <cmath>
#include <cstddef>

namespace audioapi::test {

/// The quantum `context` would hand its nodes if it rendered `framesToProcess` frames from `time`.
inline RenderQuantum
quantumAt(BaseAudioContext &context, double time, int framesToProcess = RENDER_QUANTUM_SIZE) {
  const float sampleRate = context.getSampleRate();
  return RenderQuantum{
      .context = &context,
      .time = time,
      .sampleFrame = static_cast<std::size_t>(std::llround(time * sampleRate)),
      .sampleRate = sampleRate,
      .framesToProcess = framesToProcess};
}

/// The quantum `context` hands its nodes when it renders `framesToProcess` frames next.
inline RenderQuantum currentQuantum(
    BaseAudioContext &context,
    int framesToProcess = RENDER_QUANTUM_SIZE) {
  return RenderQuantum{
      .context = &context,
      .time = context.getCurrentTime(),
      .sampleFrame = context.getCurrentSampleFrame(),
      .sampleRate = context.getSampleRate(),
      .framesToProcess = framesToProcess};
}

} // namespace audioapi::test
