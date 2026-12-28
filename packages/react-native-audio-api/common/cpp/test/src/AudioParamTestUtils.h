#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/utils/Constants.h>

#include <algorithm>
#include <vector>

namespace audioapi::test {

/// Modulates `param` for one quantum the way a connected node does: `values` from the first frame
/// on, silence after them.
inline void modulate(AudioParam &param, const std::vector<float> &values) {
  DSPAudioBuffer output(RENDER_QUANTUM_SIZE, 1, 44100.0f); // NOLINT
  std::ranges::copy(values, output.getChannel(0)->begin());
  param.setModulation({&output});
}

} // namespace audioapi::test
