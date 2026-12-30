#include <audioapi/dsp/TimeStretcher.h>
#include <audioapi/utils/Constants.h>

#include <algorithm>
#include <cmath>
#include <optional>

namespace audioapi::dsp {

void TimeStretcher::configure(size_t channels, float sampleRate) {
  wsola_.configure(channels, sampleRate);
  readBlock_ = DSPAudioBuffer(RENDER_QUANTUM_SIZE, static_cast<int>(channels), sampleRate);
}

bool TimeStretcher::render(
    FrameReader &reader,
    DSPAudioBuffer &output,
    size_t startOffset,
    size_t frames,
    float rate,
    float pitchFactor) {
  const double framesPlayed = static_cast<double>(rate) * static_cast<double>(frames);
  const bool isWholeInputRead = readAhead(
      reader,
      framesPlayed + static_cast<double>(wsola_.getLookAheadFrames(rate, pitchFactor)),
      frames,
      pitchFactor);

  std::optional<size_t> framesUntilEnd;
  if (isWholeInputRead) {
    // As many frames as the source would last without the stretcher.
    constexpr double ROUNDING_SLACK = 1e-6;
    framesUntilEnd = static_cast<size_t>(
        std::max(0.0, std::ceil(heldFrames_ / static_cast<double>(rate) - ROUNDING_SLACK)));
  }
  wsola_.process(readBlock_, 0, output, frames, rate, pitchFactor, framesUntilEnd, startOffset);
  heldFrames_ = std::max(0.0, heldFrames_ - framesPlayed);
  return framesUntilEnd && *framesUntilEnd <= frames;
}

bool TimeStretcher::readAhead(
    FrameReader &reader,
    double frames,
    size_t outputFrames,
    float pitchFactor) {
  size_t framesRead = 0;
  // After a drop from a high rate, what is synthesized next can lie beyond the usual look-ahead.
  while (!wsola_.prime(readBlock_, framesRead, outputFrames, pitchFactor) || heldFrames_ < frames) {
    framesRead = reader.read(readBlock_, RENDER_QUANTUM_SIZE);
    heldFrames_ += static_cast<double>(framesRead);
    if (framesRead < RENDER_QUANTUM_SIZE) {
      // Nothing more to wait for, however little there is.
      wsola_.prime(readBlock_, framesRead, 0, pitchFactor);
      return true;
    }
  }
  return false;
}

size_t TimeStretcher::giveBack() {
  const size_t frames = wsola_.dropUnusedInput(static_cast<size_t>(heldFrames_));
  heldFrames_ -= static_cast<double>(frames);
  return frames;
}

} // namespace audioapi::dsp
