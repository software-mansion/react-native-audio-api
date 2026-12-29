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

size_t TimeStretcher::render(
    FrameReader &reader,
    DSPAudioBuffer &output,
    size_t startOffset,
    size_t frames,
    float rate,
    float pitchFactor) {
  const double framesPlayed = static_cast<double>(rate) * static_cast<double>(frames);
  // WSOLA needs input past the playhead to find good splices and to see the end coming.
  const bool isEnoughRead = readAhead(
      reader,
      framesPlayed + static_cast<double>(wsola_.getLookAheadFrames(rate, pitchFactor)),
      frames,
      pitchFactor);
  // A short read can also mean that the reader is late.
  const bool isReaderDone = !isEnoughRead && reader.hasEnded();

  // Starting with too little would run dry right away, so collect more first. Not needed when the
  // pitch follows the speed: without splices, frames can be played as they come.
  if (!isEnoughRead && !isReaderDone && !isPlaying_ && rate != pitchFactor) {
    output.zero();
    return 0;
  }

  // Set at the end, or when the reader is too late for a usual block: WSOLA then lands on the last
  // held frame. If more input comes later, it goes on from there.
  std::optional<size_t> framesUntilEnd;
  if (isReaderDone || (!isEnoughRead && !wsola_.append(readBlock_, 0, frames, pitchFactor))) {
    // How long the held frames last at this rate. The slack keeps rounding from adding a frame.
    constexpr double ROUNDING_SLACK = 1e-6;
    framesUntilEnd = static_cast<size_t>(
        std::max(0.0, std::ceil(heldFrames_ / static_cast<double>(rate) - ROUNDING_SLACK)));
  }
  wsola_.render(output, startOffset, frames, rate, pitchFactor, framesUntilEnd);

  const size_t framesRendered = std::min(frames, framesUntilEnd.value_or(frames));
  // Exactly 0 after the last held frame, because callers check that to detect the end.
  heldFrames_ = framesUntilEnd == framesRendered ? 0.0 : std::max(0.0, heldFrames_ - framesPlayed);
  isPlaying_ = framesRendered == frames;
  return framesRendered;
}

bool TimeStretcher::readAhead(
    FrameReader &reader,
    double frames,
    size_t outputFrames,
    float pitchFactor) {
  size_t framesRead = 0;
  // After a drop from a high rate, what is synthesized next can lie beyond the usual look-ahead.
  while (!wsola_.append(readBlock_, framesRead, outputFrames, pitchFactor) ||
         heldFrames_ < frames) {
    framesRead = reader.read(readBlock_, RENDER_QUANTUM_SIZE);
    heldFrames_ += static_cast<double>(framesRead);
    if (framesRead < RENDER_QUANTUM_SIZE) {
      wsola_.append(readBlock_, framesRead, 0, pitchFactor);
      return false;
    }
  }
  return true;
}

void TimeStretcher::reset() {
  wsola_.reset();
  heldFrames_ = 0.0;
  isPlaying_ = false;
}

size_t TimeStretcher::giveBack() {
  const size_t frames = wsola_.dropUnusedInput(static_cast<size_t>(heldFrames_));
  heldFrames_ -= static_cast<double>(frames);
  return frames;
}

} // namespace audioapi::dsp
