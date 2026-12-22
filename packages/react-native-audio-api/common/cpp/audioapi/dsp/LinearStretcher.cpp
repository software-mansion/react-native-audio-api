#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/dsp/LinearStretcher.h>

#include <algorithm>
#include <cmath>

namespace audioapi::dsp {

size_t LinearStretcher::getRequiredInputFrames(size_t outputFrames, float playbackRate) const {
  const double lastPosition =
      position_ + static_cast<double>(playbackRate) * static_cast<double>(outputFrames - 1);
  // The last output frame interpolates frames floor(lastPosition) and floor(lastPosition) + 1.
  return static_cast<size_t>(lastPosition) + 2 - HISTORY_FRAMES;
}

void LinearStretcher::process(
    const DSPAudioBuffer &input,
    size_t inputFrames,
    DSPAudioBuffer &output,
    size_t outputFrames,
    float playbackRate) {
  if (inputFrames == 0 && getRequiredInputFrames(outputFrames, playbackRate) > 0) {
    output.zero();
    return;
  }

  const auto rate = static_cast<double>(playbackRate);
  const size_t bufferedFrames = HISTORY_FRAMES + inputFrames;
  for (size_t ch = 0; ch < output.getNumberOfChannels(); ++ch) {
    auto &history = history_[ch];
    const auto source = input.getChannel(ch)->span();
    const auto frameAt = [&history, source](size_t index) {
      return index < HISTORY_FRAMES ? history[index] : source[index - HISTORY_FRAMES];
    };

    float *destination = output.getChannel(ch)->begin();
    for (size_t frame = 0; frame < outputFrames; ++frame) {
      const double position = position_ + rate * static_cast<double>(frame);
      const auto index = static_cast<size_t>(position);
      destination[frame] = index + 1 < bufferedFrames
          ? std::lerp(
                frameAt(index),
                frameAt(index + 1),
                static_cast<float>(position - static_cast<double>(index)))
          : frameAt(bufferedFrames - 1);
    }

    history = {frameAt(bufferedFrames - 2), frameAt(bufferedFrames - 1)};
  }

  // Slide by the frames taken. Capped so a starved block cannot make the next one need more input
  // than a block at this rate normally does.
  position_ = std::min(
      position_ + rate * static_cast<double>(outputFrames) - static_cast<double>(inputFrames),
      static_cast<double>(HISTORY_FRAMES - 1) + rate);
  output.zero(outputFrames, output.getSize() - outputFrames);
}

size_t
LinearStretcher::drainOutput(DSPAudioBuffer &output, size_t outputFrames, float playbackRate) {
  constexpr size_t LAST_FRAME = HISTORY_FRAMES - 1;

  size_t rendered = 0;
  while (rendered < outputFrames && position_ <= static_cast<double>(LAST_FRAME)) {
    const auto index = static_cast<size_t>(position_);
    const auto factor = static_cast<float>(position_ - static_cast<double>(index));
    for (size_t ch = 0; ch < output.getNumberOfChannels(); ++ch) {
      output.getChannel(ch)->begin()[rendered] =
          dsp::linearInterpolate(history_[ch], index, std::min(index + 1, LAST_FRAME), factor);
    }
    position_ += static_cast<double>(playbackRate);
    ++rendered;
  }
  return rendered;
}

void LinearStretcher::reset() {
  // Past the history, so what it holds is never played.
  position_ = HISTORY_FRAMES;
}

} // namespace audioapi::dsp
