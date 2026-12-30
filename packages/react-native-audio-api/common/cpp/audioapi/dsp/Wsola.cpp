#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/dsp/VectorMath.h>
#include <audioapi/dsp/Wsola.h>
#include <audioapi/utils/Constants.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

namespace audioapi::dsp {
namespace {

size_t framesFromMs(float sampleRate, float ms) {
  return static_cast<size_t>(std::max(1.0f, std::round(sampleRate * ms / 1000.0f)));
}

float periodicHann(size_t n, size_t size) {
  return 0.5f * (1.0f - std::cos(2.0f * PI * static_cast<float>(n) / static_cast<float>(size)));
}

/// The search first compares copies of the audio that are this many times shorter. That is so much
/// cheaper that it can try candidates closer together than a first pass over the full audio could,
/// and so finds better ones.
constexpr int COARSE_FRAMES = 4;
/// Between two candidates of the first pass, in its shorter frames.
constexpr int COARSE_STEP = 2;

void sumUpFrames(const std::vector<float> &input, std::vector<float> &output) {
  for (size_t i = 0; i < output.size(); ++i) {
    const float *frames = input.data() + i * COARSE_FRAMES;
    float sum = 0.0f;
    for (int frame = 0; frame < COARSE_FRAMES; ++frame) {
      sum += frames[frame];
    }
    output[i] = sum;
  }
}

/// In frames of the audio that is searched.
struct Candidates {
  int first;
  int last;
  int step;
  /// Those from skipFrom to skipTo are left out.
  int skipFrom;
  int skipTo;
};

/// @brief Finds where in @p span the next frames are the most like @p target.
/// @return Nothing when no candidate is left.
std::optional<int> findMostSimilar(
    const std::vector<std::vector<float>> &target,
    const std::vector<std::vector<float>> &span,
    const Candidates &candidates) {
  static constexpr float EPSILON = 1e-12f;
  const size_t channels = target.size();
  const size_t frames = target[0].size();

  std::array<float, MAX_CHANNEL_COUNT> targetEnergies{};
  // Of the candidate's frames. Updated from one candidate to the next, in double, so that a quiet
  // one after a loud one keeps its precision.
  std::array<double, MAX_CHANNEL_COUNT> energies{};
  for (size_t channel = 0; channel < channels; ++channel) {
    targetEnergies[channel] = dsp::sumOfSquares(target[channel].data(), frames);
    const float *first = span[channel].data() + candidates.first;
    for (size_t frame = 0; frame < frames; ++frame) {
      energies[channel] += static_cast<double>(first[frame]) * static_cast<double>(first[frame]);
    }
  }

  float bestScore = -std::numeric_limits<float>::infinity();
  std::optional<int> best;
  for (int offset = candidates.first; offset <= candidates.last; offset += candidates.step) {
    const bool isSkipped = offset >= candidates.skipFrom && offset <= candidates.skipTo;
    float score = 0.0f;
    for (size_t channel = 0; channel < channels; ++channel) {
      const float *candidate = span[channel].data() + offset;
      if (!isSkipped) {
        const auto energy = static_cast<float>(std::max(0.0, energies[channel]));
        score += dsp::dotProduct(target[channel].data(), candidate, frames) /
            std::sqrt(targetEnergies[channel] * energy + EPSILON);
      }
      if (offset + candidates.step <= candidates.last) {
        for (int frame = 0; frame < candidates.step; ++frame) {
          const auto removed = static_cast<double>(candidate[frame]);
          const auto added = static_cast<double>(candidate[frame + static_cast<int>(frames)]);
          energies[channel] += added * added - removed * removed;
        }
      }
    }
    if (!isSkipped && score > bestScore) {
      bestScore = score;
      best = offset;
    }
  }
  return best;
}

} // namespace

void Wsola::configure(size_t channels, float sampleRate) {
  channels_ = channels;
  sampleRate_ = sampleRate > 0.0f ? sampleRate : DEFAULT_SAMPLE_RATE;

  windowSize_ = framesFromMs(sampleRate_, OLA_WINDOW_MS);
  windowSize_ += windowSize_ & 1U;
  hopSize_ = windowSize_ / 2;
  searchIntervalFrames_ = framesFromMs(sampleRate_, SEARCH_INTERVAL_MS);
  maxInputFrames_ = framesFromMs(sampleRate_, 500.0f);
  excludeIntervalFrames_ = framesFromMs(sampleRate_, 3.3f);

  olaWindow_.assign(windowSize_, 0.0f);
  for (size_t i = 0; i < windowSize_; ++i) {
    olaWindow_[i] = periodicHann(i, windowSize_);
  }

  transitionWindow_.assign(windowSize_ * 2, 0.0f);
  for (size_t i = 0; i < transitionWindow_.size(); ++i) {
    transitionWindow_[i] = periodicHann(i, transitionWindow_.size());
  }

  inputQueue_.assign(channels_, {});
  outputQueue_.assign(channels_, {});
  const size_t inputQueueCapacity = maxInputFrames_ + searchIntervalFrames_ + windowSize_ +
      static_cast<size_t>(RENDER_QUANTUM_SIZE * 4);
  const size_t outputQueueCapacity = hopSize_ * 4 + static_cast<size_t>(RENDER_QUANTUM_SIZE * 4);
  for (auto &channel : inputQueue_) {
    channel.reserve(inputQueueCapacity);
  }
  for (auto &channel : outputQueue_) {
    channel.reserve(outputQueueCapacity);
  }
  pendingOverlap_.assign(channels_, std::vector<float>(hopSize_, 0.0f));
  targetBlock_.assign(channels_, std::vector<float>(windowSize_, 0.0f));
  optimalBlock_.assign(channels_, std::vector<float>(windowSize_, 0.0f));
  // Search span covers every candidate offset [0, searchIntervalFrames_) plus a
  // full trailing window, so any candidate slice stays in bounds.
  // A hop more for the landing search, which also compares what follows each candidate.
  searchSpan_.assign(
      channels_, std::vector<float>(searchIntervalFrames_ + windowSize_ + hopSize_, 0.0f));
  coarseTarget_.assign(channels_, std::vector<float>(windowSize_ / COARSE_FRAMES, 0.0f));
  coarseSpan_.assign(
      channels_, std::vector<float>((searchIntervalFrames_ + windowSize_) / COARSE_FRAMES, 0.0f));

  reset();
}

void Wsola::reset() {
  outputTime_ = 0.0;
  synthesisPosition_ = 0.0;
  targetBlockIndex_ = 0;
  searchBlockIndex_ = 0;
  outputReadIndex_ = 0;
  inputOffset_ = 0.0;
  overlapIsPlainInput_ = false;
  copiedFrames_ = 0;

  for (auto &channel : inputQueue_) {
    channel.clear();
  }
  for (auto &channel : outputQueue_) {
    channel.clear();
  }
  for (auto &channel : pendingOverlap_) {
    std::ranges::fill(channel, 0.0f);
  }
}

void Wsola::render(
    DSPAudioBuffer &output,
    size_t outputOffset,
    size_t outputFrames,
    float playbackRate,
    float pitchFactor,
    std::optional<size_t> framesUntilEnd) {
  output.zero();

  setPitchFactor(pitchFactor);

  if (channels_ == 0 || windowSize_ == 0 || playbackRate <= 0.0f || outputFrames == 0) {
    return;
  }

  if (framesUntilEnd) {
    landQueuedOutput(*framesUntilEnd);
  }

  size_t rendered = 0;
  const auto unsynthesizedFrames = [&]() -> std::optional<size_t> {
    if (!framesUntilEnd) {
      return std::nullopt;
    }
    const size_t synthesized = rendered + availableOutputFrames();
    return *framesUntilEnd > synthesized ? *framesUntilEnd - synthesized : 0;
  };

  while (rendered < outputFrames) {
    rendered += writeOutput(output, outputOffset + rendered, outputFrames - rendered);
    if (rendered >= outputFrames) {
      break;
    }
    if (!runOneIteration(playbackRate, unsynthesizedFrames())) {
      break;
    }
  }

  if (playbackRate < 1.0f && rendered >= outputFrames &&
      availableOutputFrames() < outputFrames * 2) {
    runOneIteration(playbackRate, unsynthesizedFrames());
  }
}

bool Wsola::append(
    const DSPAudioBuffer &input,
    size_t inputFrames,
    size_t outputFrames,
    float pitchFactor) {
  setPitchFactor(pitchFactor);
  for (size_t channel = 0; channel < channels_; ++channel) {
    const float *source = input.getChannel(channel)->begin();
    inputQueue_[channel].insert(inputQueue_[channel].end(), source, source + inputFrames);
  }

  // The queue limit bounds the work at extreme pitch factors and keeps within its reservation.
  if (availableOutputFrames() < outputFrames && !canRunIteration() &&
      getBufferedInputFrames() < maxInputFrames_) {
    return false;
  }

  if (synthesisPosition_ == 0.0) {
    // The first block crossfades with the overlap of the one before it. Overlapping the same
    // frames makes that crossfade reproduce the input.
    fillBlock(pendingOverlap_, 0);
    overlapIsPlainInput_ = true;
    overlapPitchFactor_ = pitchFactor_;
  }
  return true;
}

void Wsola::setPitchFactor(float pitchFactor) {
  const float newFactor = pitchFactor > 0.0f ? pitchFactor : 1.0f;
  if (newFactor == pitchFactor_) {
    return;
  }
  const double target = toInputIndex(targetBlockIndex_);
  const double position = toInputIndex(synthesisPosition_);
  const bool hasStarted = synthesisPosition_ > 0.0;
  pitchFactor_ = newFactor;
  copiedFrames_ = 0;
  if (!hasStarted) {
    return;
  }
  // Unshifted audio is copied, so it has to be on whole frames. The crossfade that every change of
  // pitch gets hides the fraction this skips.
  const double index = target / static_cast<double>(newFactor);
  targetBlockIndex_ = static_cast<int>(newFactor == 1.0f ? std::round(index) : std::floor(index));
  inputOffset_ = newFactor == 1.0f
      ? 0.0
      : target - static_cast<double>(targetBlockIndex_) * static_cast<double>(newFactor);
  synthesisPosition_ = (position - inputOffset_) / static_cast<double>(newFactor);
  moveSearchToSynthesisPosition();
}

size_t Wsola::dropUnusedInput(size_t maxFrames) {
  const size_t copied = std::min(
      {copiedFrames_,
       availableOutputFrames(),
       static_cast<size_t>(std::max(0, targetBlockIndex_))});
  if (copied > 0 && overlapIsPlainInput_) {
    for (auto &queue : outputQueue_) {
      queue.resize(queue.size() - copied);
    }
    copiedFrames_ -= copied;
    targetBlockIndex_ -= static_cast<int>(copied);
    synthesisPosition_ -= static_cast<double>(copied) * effectiveRate_;
    moveSearchToSynthesisPosition();
    fillBlock(pendingOverlap_, targetBlockIndex_);
  }

  const auto used = static_cast<size_t>(std::ceil(std::max(0.0, toInputIndex(targetBlockIndex_))));
  const size_t buffered = getBufferedInputFrames();
  const size_t frames = std::min(buffered - std::min(used, buffered), maxFrames);
  for (auto &queue : inputQueue_) {
    queue.resize(buffered - frames);
  }
  return frames;
}

size_t Wsola::availableOutputFrames() const {
  if (outputQueue_.empty() || outputQueue_[0].size() <= outputReadIndex_) {
    return 0;
  }

  return outputQueue_[0].size() - outputReadIndex_;
}

size_t Wsola::writeOutput(DSPAudioBuffer &output, size_t outputOffset, size_t outputFrames) {
  if (outputFrames == 0 || outputQueue_.empty()) {
    return 0;
  }

  const size_t availableFrames = availableOutputFrames();
  if (availableFrames == 0) {
    compactOutputQueueIfNeeded();
    return 0;
  }

  const size_t frames = std::min(outputFrames, availableFrames);
  for (size_t channel = 0; channel < channels_; ++channel) {
    auto &queue = outputQueue_[channel];
    float *destination = output.getChannel(channel)->begin() + outputOffset;
    std::copy_n(queue.begin() + static_cast<std::ptrdiff_t>(outputReadIndex_), frames, destination);
  }
  outputReadIndex_ += frames;
  compactOutputQueueIfNeeded();

  return frames;
}

void Wsola::compactOutputQueueIfNeeded() {
  if (outputQueue_.empty() || outputReadIndex_ == 0) {
    return;
  }

  const size_t queueSize = outputQueue_[0].size();
  if (outputReadIndex_ >= queueSize) {
    for (auto &queue : outputQueue_) {
      queue.clear();
    }
    outputReadIndex_ = 0;
    return;
  }

  const size_t remainingFrames = queueSize - outputReadIndex_;
  if (outputReadIndex_ < QUEUE_COMPACT_THRESHOLD_FRAMES && outputReadIndex_ < remainingFrames) {
    return;
  }

  for (auto &queue : outputQueue_) {
    queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(outputReadIndex_));
  }
  outputReadIndex_ = 0;
}

size_t Wsola::getLookAheadFrames(float playbackRate, float pitchFactor) const {
  // The end becomes known this far ahead, plus what the search reads past the playhead.
  const auto landing =
      static_cast<float>(getLandingFrames(playbackRate / pitchFactor) + hopSize_) * playbackRate;
  const float search =
      static_cast<float>(searchIntervalFrames_ + windowSize_ * 2) * std::max(pitchFactor, 1.0f);
  return std::min(static_cast<size_t>(landing + search), maxInputFrames_ / 2);
}

size_t Wsola::getLandingFrames(float effectiveRate) const {
  // The final stretch plays at rate 1, so the longer it is, the further it starts from where the
  // playhead should be. Keep that within what the search allows everywhere else.
  const float drift = std::fabs(effectiveRate - 1.0f);
  const auto longest = static_cast<float>(LANDING_HOPS * hopSize_);
  const float allowed = static_cast<float>(searchIntervalFrames_) / 2.0f;
  const float frames = drift * longest <= allowed ? longest : allowed / drift;
  // Fewer hops than this leave too few splices to share out what is left to skip, and a splice out
  // of phase is heard as a dip in level.
  constexpr size_t MIN_LANDING_HOPS = 5;
  return std::max(static_cast<size_t>(frames), MIN_LANDING_HOPS * hopSize_);
}

bool Wsola::runOneIteration(float playbackRate, std::optional<size_t> framesUntilEnd) {
  if (framesUntilEnd) {
    if (*framesUntilEnd == 0) {
      return false;
    }
    if (*framesUntilEnd <= getLandingFrames(playbackRate / pitchFactor_)) {
      synthesizeLandingBlock(playbackRate, *framesUntilEnd);
    } else {
      keepSearchWithinInput();
      synthesizeBlock(playbackRate);
    }
    return true;
  }

  if (!canRunIteration()) {
    if (getBufferedInputFrames() < maxInputFrames_) {
      return false;
    }
    // At an extreme pitch the queue is full before it holds a whole search window.
    keepSearchWithinInput();
  }

  synthesizeBlock(playbackRate);
  return true;
}

void Wsola::keepSearchWithinInput() {
  // What is picked has to last for this block and for the crossfade of the next one.
  const int lastCandidate = getEndIndex() - static_cast<int>(windowSize_ + hopSize_);
  if (lastCandidate > 0) {
    searchBlockIndex_ =
        std::min(searchBlockIndex_, lastCandidate - static_cast<int>(searchIntervalFrames_) + 1);
  }
}

void Wsola::synthesizeBlock(float playbackRate) {
  const bool transitionNeeded = !targetIsWithinSearchRegion();
  const int optimalIndex = transitionNeeded ? findOptimalBlockIndex() : targetBlockIndex_;

  fillBlock(optimalBlock_, optimalIndex);

  if (transitionNeeded) {
    fillBlock(targetBlock_, targetBlockIndex_);
    for (size_t channel = 0; channel < channels_; ++channel) {
      for (size_t frame = 0; frame < windowSize_; ++frame) {
        optimalBlock_[channel][frame] = optimalBlock_[channel][frame] * transitionWindow_[frame] +
            targetBlock_[channel][frame] * transitionWindow_[windowSize_ + frame];
      }
    }
  }

  emitBlock(hopSize_, !transitionNeeded);
  // A transition blends the old position into the second half of the block as well.
  overlapIsPlainInput_ = !transitionNeeded;

  targetBlockIndex_ = optimalIndex + static_cast<int>(hopSize_);
  updateOutputTime(playbackRate, static_cast<double>(hopSize_));
  removeOldInputFrames(playbackRate);
}

float Wsola::shortFadeIn(size_t frame, size_t frames) const {
  if (frames < 2) {
    return 1.0f;
  }
  // From 0 to 1, the middle of the window: the first frame is all old audio, the last all new.
  // Between two of its points, because rounding to one of them would be heard as noise.
  const float position = static_cast<float>(frame * hopSize_) / static_cast<float>(frames - 1);
  const auto index = static_cast<size_t>(position);
  return linearInterpolate(
      olaWindow_[index], olaWindow_[index + 1], position - static_cast<float>(index));
}

void Wsola::emitBlock(size_t frames, bool isContinuation) {
  const bool isCopy = isContinuation && overlapIsPlainInput_ && overlapPitchFactor_ == pitchFactor_;
  compactOutputQueueIfNeeded();

  for (size_t channel = 0; channel < channels_; ++channel) {
    const auto &block = optimalBlock_[channel];
    auto &overlap = pendingOverlap_[channel];
    auto &output = outputQueue_[channel];

    if (isCopy) {
      output.insert(
          output.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(frames));
    } else {
      for (size_t frame = 0; frame < frames; ++frame) {
        const float weight = frames == hopSize_ ? olaWindow_[frame] : shortFadeIn(frame, frames);
        output.push_back(overlap[frame] * (1.0f - weight) + block[frame] * weight);
      }
    }
    std::copy_n(block.begin() + static_cast<std::ptrdiff_t>(hopSize_), hopSize_, overlap.begin());
  }
  overlapPitchFactor_ = pitchFactor_;
  copiedFrames_ = isCopy ? copiedFrames_ + frames : 0;
}

void Wsola::synthesizeLandingBlock(float playbackRate, size_t framesUntilEnd) {
  const int endIndex = getEndIndex();
  // Playing on from here without another splice reaches the last input frame just in time.
  const int landingIndex = endIndex - static_cast<int>(framesUntilEnd);

  // Input shorter than a few hops needs shorter ones, to have room for splices at all.
  constexpr int HOPS_IN_SHORT_INPUT = 4;
  const auto hop = static_cast<size_t>(
      std::clamp(endIndex / HOPS_IN_SHORT_INPUT, 1, static_cast<int>(hopSize_)));

  const bool isLastSplice = framesUntilEnd < 2 * hop;
  int blockIndex = landingIndex;
  if (!isLastSplice && targetBlockIndex_ != landingIndex &&
      (landingIndex < 0 ||
       similarity(targetBlockIndex_, landingIndex, 2 * hop) < LANDING_SIMILARITY)) {
    blockIndex = findBlockTowardsLanding(landingIndex, hop);
  }

  const size_t frames = std::min(framesUntilEnd, hop);
  const bool isContinuation = blockIndex == targetBlockIndex_;
  fillBlock(optimalBlock_, blockIndex);
  emitBlock(frames, isContinuation);

  targetBlockIndex_ = blockIndex + static_cast<int>(frames);
  fillBlock(pendingOverlap_, targetBlockIndex_);
  overlapIsPlainInput_ = true;
  updateOutputTime(playbackRate, static_cast<double>(frames));
  // With a slow reader this is not the real end, and blocks can land many times in a row. Without
  // this, played input would pile up.
  removeOldInputFrames(playbackRate);
}

int Wsola::getEndIndex() const {
  return static_cast<int>(std::lround(
      (static_cast<double>(getBufferedInputFrames()) - inputOffset_) /
      static_cast<double>(pitchFactor_)));
}

void Wsola::landQueuedOutput(size_t framesUntilEnd) {
  const size_t queued = availableOutputFrames();
  // Anything shorter than a hop is too short to splice to the landing on its own.
  if (framesUntilEnd == 0 || queued + hopSize_ <= framesUntilEnd) {
    return;
  }
  const int endIndex = getEndIndex();
  if (targetBlockIndex_ + static_cast<int>(framesUntilEnd) - static_cast<int>(queued) == endIndex) {
    return;
  }

  const int landingIndex = endIndex - static_cast<int>(framesUntilEnd);
  // The final stretch cannot be faded to before the input begins.
  const auto fadeStart = static_cast<size_t>(std::max(0, -landingIndex));
  const size_t fadeFrames =
      std::min(framesUntilEnd - std::min(fadeStart, framesUntilEnd), hopSize_);
  for (size_t channel = 0; channel < channels_; ++channel) {
    auto &queue = outputQueue_[channel];
    if (queued < framesUntilEnd) {
      const auto &overlap = pendingOverlap_[channel];
      queue.insert(
          queue.end(),
          overlap.begin(),
          overlap.begin() + static_cast<std::ptrdiff_t>(framesUntilEnd - queued));
    }
    queue.resize(outputReadIndex_ + framesUntilEnd);
    for (size_t frame = 0; frame < framesUntilEnd; ++frame) {
      if (frame < fadeStart) {
        continue;
      }
      const float landing = sampleAt(channel, landingIndex + static_cast<int>(frame));
      const size_t faded = frame - fadeStart;
      const float weight = faded < fadeFrames ? shortFadeIn(faded, fadeFrames) : 1.0f;
      float &sample = queue[outputReadIndex_ + frame];
      sample += (landing - sample) * weight;
    }
  }
  targetBlockIndex_ = endIndex;
  copiedFrames_ = 0;
}

float Wsola::similarity(int firstIndex, int secondIndex, size_t frames) {
  fillBlock(targetBlock_, firstIndex);
  fillBlock(optimalBlock_, secondIndex);
  static constexpr float EPSILON = 1e-12f;
  float score = 0.0f;
  for (size_t channel = 0; channel < channels_; ++channel) {
    const float *first = targetBlock_[channel].data();
    const float *second = optimalBlock_[channel].data();
    const float energies = dsp::sumOfSquares(first, frames) * dsp::sumOfSquares(second, frames);
    score += dsp::dotProduct(first, second, frames) / std::sqrt(energies + EPSILON);
  }
  return score / static_cast<float>(channels_);
}

int Wsola::findBlockTowardsLanding(int landingIndex, size_t hop) {
  static constexpr float EPSILON = 1e-12f;
  // Whatever is picked has to last for this hop and for the crossfade of the next one.
  const int lastCandidate = std::max(0, getEndIndex() - 2 * static_cast<int>(hop));
  const int halfSearch = static_cast<int>(searchIntervalFrames_) / 2;
  const int firstCandidate =
      std::clamp((targetBlockIndex_ + landingIndex) / 2 - halfSearch, 0, lastCandidate);
  const int candidateCount =
      std::min(static_cast<int>(searchIntervalFrames_), lastCandidate - firstCandidate + 1);
  const size_t compared = 2 * hop;
  const int nextLandingIndex = landingIndex + static_cast<int>(hop);

  fillBlock(targetBlock_, targetBlockIndex_);
  fillBlock(optimalBlock_, std::max(0, nextLandingIndex));
  for (size_t channel = 0; channel < channels_; ++channel) {
    auto &span = searchSpan_[channel];
    readInput(channel, firstCandidate, span.data(), span.size());
  }

  // Two splices are scored together: onto the candidate, and a hop later from it to the landing.
  const auto scoreAt = [&](int offset) {
    float score = 0.0f;
    for (size_t channel = 0; channel < channels_; ++channel) {
      const auto scoreSplice = [&](const float *from, const float *to) {
        const float energies = dsp::sumOfSquares(from, compared) * dsp::sumOfSquares(to, compared);
        return dsp::dotProduct(from, to, compared) / std::sqrt(energies + EPSILON);
      };
      const float *candidate = searchSpan_[channel].data() + offset;
      score += scoreSplice(targetBlock_[channel].data(), candidate);
      if (nextLandingIndex >= 0) {
        score += scoreSplice(optimalBlock_[channel].data(), candidate + hop);
      }
    }
    return score;
  };

  const int step = static_cast<int>(SEARCH_DECIMATION);
  float bestScore = -std::numeric_limits<float>::infinity();
  int best = 0;
  const auto scan = [&](int from, int to, int increment) {
    for (int offset = from; offset < to; offset += increment) {
      const float score = scoreAt(offset);
      if (score > bestScore) {
        bestScore = score;
        best = offset;
      }
    }
  };
  scan(0, candidateCount, step);
  const int coarse = best;
  scan(std::max(0, coarse - step + 1), std::min(candidateCount, coarse + step), 1);
  return firstCandidate + best;
}

bool Wsola::canRunIteration() const {
  if (inputQueue_.empty()) {
    return false;
  }

  const int inputFrames = static_cast<int>(inputQueue_[0].size());
  const int searchBlockSize = static_cast<int>(searchIntervalFrames_ + windowSize_ - 1);

  if (maxSourceIndexForBlock(targetBlockIndex_) >= inputFrames) {
    return false;
  }

  // Playing on from the target needs no search.
  return targetIsWithinSearchRegion() ||
      maxSourceIndexForBlock(searchBlockIndex_ + searchBlockSize - 1) < inputFrames;
}

bool Wsola::targetIsWithinSearchRegion() const {
  const int searchBlockSize = static_cast<int>(searchIntervalFrames_ + windowSize_ - 1);
  return targetBlockIndex_ >= searchBlockIndex_ &&
      targetBlockIndex_ + static_cast<int>(windowSize_) <= searchBlockIndex_ + searchBlockSize;
}

void Wsola::fillSearchSpan() {
  const size_t spanLength = searchIntervalFrames_ + windowSize_;
  for (size_t channel = 0; channel < channels_; ++channel) {
    readInput(channel, searchBlockIndex_, searchSpan_[channel].data(), spanLength);
    sumUpFrames(searchSpan_[channel], coarseSpan_[channel]);
    sumUpFrames(targetBlock_[channel], coarseTarget_[channel]);
  }
}

int Wsola::findOptimalBlockIndex() {
  fillBlock(targetBlock_, targetBlockIndex_);
  fillSearchSpan();

  // There is only silence before the first input frame.
  const int first = std::max(0, -searchBlockIndex_);
  const int last = static_cast<int>(searchIntervalFrames_) - 1;
  const int previousOptimal = targetBlockIndex_ - static_cast<int>(hopSize_) - searchBlockIndex_;
  const int excludeHalf = static_cast<int>(excludeIntervalFrames_ / 2);
  const int skipFrom = previousOptimal - excludeHalf;
  const int skipTo = previousOptimal + excludeHalf;

  const auto inCoarseFrames = [](int frames) {
    return static_cast<double>(frames) / static_cast<double>(COARSE_FRAMES);
  };
  const auto coarse = findMostSimilar(
      coarseTarget_,
      coarseSpan_,
      {.first = static_cast<int>(std::ceil(inCoarseFrames(first))),
       .last = last / COARSE_FRAMES,
       .step = COARSE_STEP,
       .skipFrom = static_cast<int>(std::ceil(inCoarseFrames(skipFrom))),
       .skipTo = static_cast<int>(std::floor(inCoarseFrames(skipTo)))});
  if (!coarse) {
    return searchBlockIndex_ + first;
  }

  // Up to the neighbors of the candidate that won.
  const int center = *coarse * COARSE_FRAMES;
  constexpr int REACH = COARSE_FRAMES * COARSE_STEP;
  const auto best = findMostSimilar(
      targetBlock_,
      searchSpan_,
      {.first = std::max(first, center - REACH),
       .last = std::min(last, center + REACH),
       .step = 1,
       .skipFrom = skipFrom,
       .skipTo = skipTo});
  return searchBlockIndex_ + best.value_or(center);
}

int Wsola::maxSourceIndexForBlock(int blockStartFrame) const {
  if (windowSize_ == 0) {
    return blockStartFrame;
  }

  return static_cast<int>(
      std::ceil(toInputIndex(blockStartFrame + static_cast<int>(windowSize_) - 1)));
}

float Wsola::sampleAt(size_t channel, int frameIndex) const {
  if (frameIndex < 0 || channel >= inputQueue_.size()) {
    return 0.0f;
  }

  const auto &queue = inputQueue_[channel];
  if (queue.empty()) {
    return 0.0f;
  }

  const double sourceIndex = toInputIndex(frameIndex);
  const auto maxIndex = static_cast<double>(queue.size() - 1);
  if (sourceIndex >= maxIndex) {
    return queue.back();
  }

  const auto i0 = static_cast<size_t>(sourceIndex);
  const auto i1 = i0 + 1;
  const auto frac = static_cast<float>(sourceIndex - static_cast<double>(i0));
  return queue[i0] * (1.0f - frac) + queue[i1] * frac;
}

void Wsola::readInput(size_t channel, int frameIndex, float *output, size_t frames) const {
  const auto &queue = inputQueue_[channel];
  if (pitchFactor_ != 1.0f || inputOffset_ != 0.0 || queue.empty()) {
    for (size_t frame = 0; frame < frames; ++frame) {
      output[frame] = sampleAt(channel, frameIndex + static_cast<int>(frame));
    }
    return;
  }

  // Unshifted audio needs no interpolation. This is all that playback at rate 1 does.
  const auto start = static_cast<std::ptrdiff_t>(frameIndex);
  const auto end = start + static_cast<std::ptrdiff_t>(frames);
  const auto size = static_cast<std::ptrdiff_t>(queue.size());
  const auto from = std::clamp<std::ptrdiff_t>(start, 0, std::max<std::ptrdiff_t>(end, 0));
  const auto to = std::clamp(end, std::min(from, size), size);
  float *next = std::fill_n(output, std::min(from, end) - start, 0.0f);
  if (to > from) {
    next = std::copy(queue.begin() + from, queue.begin() + to, next);
  }
  std::fill(next, output + frames, queue.back());
}

void Wsola::fillBlock(std::vector<std::vector<float>> &block, int frameIndex) const {
  for (size_t channel = 0; channel < channels_; ++channel) {
    readInput(channel, frameIndex, block[channel].data(), block[channel].size());
  }
}

void Wsola::updateOutputTime(float playbackRate, double timeChange) {
  outputTime_ += timeChange;
  // The analysis pointer walks the input in block-index frames, where one block
  // frame maps to pitchFactor_ real input frames (the resample folded into
  // sampleAt). Dividing the advance rate by pitchFactor_ keeps the real input
  // consumed per output frame equal to playbackRate, independent of pitch.
  const double effectiveRate =
      static_cast<double>(playbackRate) / static_cast<double>(pitchFactor_);
  effectiveRate_ = effectiveRate;
  synthesisPosition_ += timeChange * effectiveRate;
  moveSearchToSynthesisPosition();
}

void Wsola::moveSearchToSynthesisPosition() {
  const int searchBlockCenterIndex = static_cast<int>(synthesisPosition_ + 0.5);
  searchBlockIndex_ = searchBlockCenterIndex - static_cast<int>(searchIntervalFrames_ / 2);
}

void Wsola::removeOldInputFrames(float playbackRate) {
  // Both searches go back by half their interval, and at a slow rate the landing is behind the
  // playhead.
  const auto halfSearch = static_cast<int>(searchIntervalFrames_ / 2);
  const int earliestLanding = getEndIndex() - static_cast<int>(LANDING_HOPS * hopSize_);
  const int earliestUsedIndex =
      std::min({targetBlockIndex_, searchBlockIndex_ + halfSearch, earliestLanding}) - halfSearch;
  if (earliestUsedIndex <= 0) {
    return;
  }

  const auto framesToRemove = static_cast<size_t>(earliestUsedIndex);
  if (framesToRemove < QUEUE_COMPACT_THRESHOLD_FRAMES && inputQueue_[0].size() <= maxInputFrames_) {
    return;
  }

  compactInputQueue(framesToRemove, playbackRate);
}

void Wsola::compactInputQueue(size_t synthesisFramesToRemove, float playbackRate) {
  if (inputQueue_.empty() || synthesisFramesToRemove == 0) {
    return;
  }

  const double newStart = toInputIndex(static_cast<double>(synthesisFramesToRemove));
  const size_t queueFramesToRemove =
      std::min(inputQueue_[0].size(), static_cast<size_t>(std::floor(newStart)));
  // Without the rest, the audio would slip by a part of a frame every time, which clicks.
  inputOffset_ = newStart - static_cast<double>(queueFramesToRemove);

  for (auto &queue : inputQueue_) {
    if (queueFramesToRemove >= queue.size()) {
      queue.clear();
    } else {
      queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(queueFramesToRemove));
    }
  }

  const int removedFrames = static_cast<int>(synthesisFramesToRemove);
  targetBlockIndex_ -= removedFrames;
  searchBlockIndex_ -= removedFrames;
  synthesisPosition_ = std::max(0.0, synthesisPosition_ - static_cast<double>(removedFrames));
  const double effectiveRate =
      static_cast<double>(playbackRate) / static_cast<double>(pitchFactor_);
  if (effectiveRate > 0.0) {
    outputTime_ = std::max(0.0, outputTime_ - static_cast<double>(removedFrames) / effectiveRate);
  }
}

} // namespace audioapi::dsp
