#include <audioapi/dsp/Declicker.h>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace audioapi::dsp {

void Declicker::process(DSPAudioBuffer &block) {
  if (std::exchange(rampRequested_, false)) {
    rampFromLastFrame(block);
  }
  captureLastFrame(block);
}

void Declicker::fadeOut(DSPAudioBuffer &block) {
  block.zero();
  rampFromLastFrame(block);
  captureLastFrame(block);
}

void Declicker::rampFromLastFrame(DSPAudioBuffer &block) const {
  const size_t frames = std::min(block.getSize(), RAMP_FRAMES);
  const size_t channels = std::min(block.getNumberOfChannels(), lastFrame_.size());
  for (size_t ch = 0; ch < channels; ++ch) {
    float *data = block.getChannel(ch)->begin();
    const float start = lastFrame_[ch];
    for (size_t frame = 0; frame < frames; ++frame) {
      const float mix = static_cast<float>(frame + 1) / static_cast<float>(frames);
      data[frame] = start + (data[frame] - start) * mix;
    }
  }
}

void Declicker::captureLastFrame(const DSPAudioBuffer &block) {
  const size_t channels = std::min(block.getNumberOfChannels(), lastFrame_.size());
  for (size_t ch = 0; ch < channels; ++ch) {
    lastFrame_[ch] = block.getChannel(ch)->span()[block.getSize() - 1];
  }
}

} // namespace audioapi::dsp
