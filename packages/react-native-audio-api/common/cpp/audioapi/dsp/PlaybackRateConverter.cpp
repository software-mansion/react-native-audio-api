#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/PlaybackRateConverter.h>

#include <algorithm>
#include <cmath>

namespace audioapi::dsp {

void PlaybackRateConverter::configure(size_t channels, float sampleRate) {
  wsolaStretcher_.configure(channels, sampleRate);
  // Worst case: a block at the maximum rate plus a full WSOLA warm-up.
  inputBuffer_ = DSPAudioBuffer(
      static_cast<size_t>(std::ceil(MAX_PLAYBACK_RATE * RENDER_QUANTUM_SIZE)) +
          wsolaStretcher_.getRequiredInputFrames(),
      static_cast<int>(channels),
      sampleRate);
}

bool PlaybackRateConverter::updateMode(float playbackRate, bool preservesPitch) {
  auto mode = Mode::Passthrough;
  if (!preservesPitch) {
    mode = Mode::Linear;
  } else if (playbackRate != 1.0f) {
    mode = Mode::Wsola;
  }

  if (mode == mode_) {
    return false;
  }
  mode_ = mode;
  reset();
  return true;
}

size_t PlaybackRateConverter::getRequiredInputFrames(size_t outputFrames, float playbackRate)
    const {
  switch (mode_) {
    case Mode::Passthrough:
      return outputFrames;
    case Mode::Linear:
      return linearStretcher_.getRequiredInputFrames(outputFrames, playbackRate);
    case Mode::Wsola: {
      const size_t warmupFrames = wsolaStretcher_.getRequiredInputFrames();
      return static_cast<size_t>(std::ceil(wsolaFramesDue(outputFrames, playbackRate))) +
          warmupFrames - std::min(warmupFrames, wsolaStretcher_.getBufferedInputFrames());
    }
  }
  return 0;
}

size_t PlaybackRateConverter::process(
    size_t inputFrames,
    DSPAudioBuffer &output,
    size_t outputFrames,
    float playbackRate) {
  switch (mode_) {
    case Mode::Passthrough:
      output.copy(inputBuffer_, 0, 0, inputFrames);
      output.zero(inputFrames, outputFrames - inputFrames);
      return inputFrames;
    case Mode::Linear:
      linearStretcher_.process(inputBuffer_, inputFrames, output, outputFrames, playbackRate);
      return inputFrames;
    case Mode::Wsola: {
      // Also without new input: it may still hold output from earlier blocks.
      wsolaStretcher_.process(inputBuffer_, inputFrames, output, outputFrames, playbackRate);
      const double framesDue = wsolaFramesDue(outputFrames, playbackRate);
      const double wholeFrames = std::ceil(framesDue);
      wsolaFramesAhead_ = wholeFrames - framesDue;
      return std::min(inputFrames, static_cast<size_t>(wholeFrames));
    }
  }
  return 0;
}

size_t PlaybackRateConverter::drainOutput(
    DSPAudioBuffer &output,
    size_t outputFrames,
    float playbackRate) {
  switch (mode_) {
    case Mode::Passthrough:
      return 0;
    case Mode::Linear:
      return linearStretcher_.drainOutput(output, outputFrames, playbackRate);
    case Mode::Wsola:
      return wsolaStretcher_.drainOutput(output, outputFrames, playbackRate);
  }
  return 0;
}

void PlaybackRateConverter::reset() {
  linearStretcher_.reset();
  wsolaStretcher_.reset();
  wsolaFramesAhead_ = 0.0;
}

double PlaybackRateConverter::wsolaFramesDue(size_t outputFrames, float playbackRate) const {
  return static_cast<double>(playbackRate) * static_cast<double>(outputFrames) - wsolaFramesAhead_;
}

} // namespace audioapi::dsp
