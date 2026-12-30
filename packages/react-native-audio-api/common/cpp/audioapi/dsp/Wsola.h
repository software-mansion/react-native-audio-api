#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/utils/Constants.h>

#include <cstddef>
#include <optional>
#include <vector>

namespace audioapi::dsp {

class Wsola {
 public:
  Wsola() = default;

  void configure(size_t channels, float sampleRate);
  void reset();

  [[nodiscard]] size_t getBufferedInputFrames() const {
    return inputQueue_.empty() ? 0 : inputQueue_[0].size();
  }

  /// @brief Appends input. After configure() or reset() the output starts from the first frame of it.
  /// @return Whether render() can render @p outputFrames; until then keep calling with more input,
  /// or tell render() where the end is.
  bool
  append(const DSPAudioBuffer &input, size_t inputFrames, size_t outputFrames, float pitchFactor);

  /// @param framesUntilEnd Pass when there is no more input: how many frames, counted from the first
  /// one of this call, are left to render. The output then ends on exactly the last input frame, so
  /// that a source cut in two joins up again.
  /// @param outputOffset Where in @p output to begin; the rest of it is silenced.
  void render(
      DSPAudioBuffer &output,
      size_t outputOffset,
      size_t outputFrames,
      float playbackRate,
      float pitchFactor,
      std::optional<size_t> framesUntilEnd);

  /// @brief Input to keep buffered past the playhead, so that by the time the end of the input is
  /// known there are still LANDING_HOPS left to steer towards it.
  [[nodiscard]] size_t getLookAheadFrames(float playbackRate, float pitchFactor) const;

  /// @brief Takes back the last input frames that were not rendered yet, `maxFrames` at most, so that
  /// something else can be appended in their place. Output that is waiting goes with them where it is
  /// a copy of the input.
  /// @return How many it took.
  size_t dropUnusedInput(size_t maxFrames);

  // some arbitrary value has to be set here to limit the size of the buffer for wsola algorithm
  static constexpr float MAX_PLAYBACK_RATE = 4;

 private:
  static constexpr float OLA_WINDOW_MS = 20.0f;
  static constexpr float SEARCH_INTERVAL_MS = 30.0f;
  static constexpr size_t SEARCH_DECIMATION = 12;
  static constexpr size_t QUEUE_COMPACT_THRESHOLD_FRAMES = 4096;
  static constexpr size_t LANDING_HOPS = 6;
  /// Similar enough to splice onto the final stretch of input right away.
  static constexpr float LANDING_SIMILARITY = 0.9f;

  size_t channels_{0};
  float sampleRate_{0.0f};
  size_t windowSize_{0};
  size_t hopSize_{0};
  size_t searchIntervalFrames_{0};
  size_t maxInputFrames_{0};
  size_t excludeIntervalFrames_{0};

  float pitchFactor_{1.0f};
  /// Where block index 0 is in the input queue, which only ever drops whole frames.
  double inputOffset_{0.0};

  double outputTime_{0.0};
  /// Cumulative synthesis-timeline position; advanced incrementally so rate changes do not
  /// rewrite history via outputTime_ * playbackRate.
  double synthesisPosition_{0.0};
  int targetBlockIndex_{0};
  int searchBlockIndex_{0};
  /// The pending overlap holds plain input from targetBlockIndex_ on, so carrying on from there
  /// needs no crossfade and is a copy.
  bool overlapIsPlainInput_{false};
  float overlapPitchFactor_{1.0f};
  /// How many of the last output frames are a copy of the input right before targetBlockIndex_.
  size_t copiedFrames_{0};
  double effectiveRate_{1.0};
  size_t outputReadIndex_{0};

  std::vector<float> olaWindow_;
  std::vector<float> transitionWindow_;
  std::vector<std::vector<float>> inputQueue_;
  std::vector<std::vector<float>> outputQueue_;
  std::vector<std::vector<float>> pendingOverlap_;
  std::vector<std::vector<float>> targetBlock_;
  std::vector<std::vector<float>> optimalBlock_;
  // Contiguous, pitch-resampled copy of the current search region per channel.
  // Materialized once per findOptimalBlockIndex() so every candidate window is a
  // contiguous slice, enabling SIMD cross-correlation instead of per-sample
  // interpolation inside the search loop.
  std::vector<std::vector<float>> searchSpan_;
  /// targetBlock_ and searchSpan_ with every few frames summed up into one, for a first, cheap search.
  std::vector<std::vector<float>> coarseTarget_;
  std::vector<std::vector<float>> coarseSpan_;

  /// @brief Block indices count frames at the shifted pitch, so another one gives them new values.
  void setPitchFactor(float pitchFactor);
  [[nodiscard]] double toInputIndex(double blockIndex) const {
    return blockIndex * static_cast<double>(pitchFactor_) + inputOffset_;
  }
  void moveSearchToSynthesisPosition();
  size_t availableOutputFrames() const;
  size_t writeOutput(DSPAudioBuffer &output, size_t outputOffset, size_t outputFrames);
  void compactOutputQueueIfNeeded();
  /// @return false when there is not enough input buffered for a full search window.
  bool runOneIteration(float playbackRate, std::optional<size_t> framesUntilEnd);
  /// @brief Moves the search back from the end of the input. At slow rates the playhead gets close to
  /// it long before the landing, and past the last frame there is nothing to play.
  void keepSearchWithinInput();
  void synthesizeBlock(float playbackRate);
  /// @brief synthesizeBlock for the last LANDING_HOPS: picks splices that lead to the final stretch
  /// of input, and is on it with the last one.
  void synthesizeLandingBlock(float playbackRate, size_t framesUntilEnd);
  /// @brief How long before the end to start steering towards it.
  [[nodiscard]] size_t getLandingFrames(float effectiveRate) const;
  /// @brief Redirects output that was synthesized before the end came closer, because the rate went
  /// up, or before it was known. Adds what is missing to it when that is less than a hop.
  void landQueuedOutput(size_t framesUntilEnd);
  int findBlockTowardsLanding(int landingIndex, size_t hop);
  /// @brief One past the last block index that still reads buffered input.
  [[nodiscard]] int getEndIndex() const;
  float similarity(int firstIndex, int secondIndex, size_t frames);
  /// @brief Weight of the new audio in a crossfade of `frames`, complete with the last one.
  [[nodiscard]] float shortFadeIn(size_t frame, size_t frames) const;
  void emitBlock(size_t frames, bool isContinuation);
  bool canRunIteration() const;
  bool targetIsWithinSearchRegion() const;
  int findOptimalBlockIndex();
  void fillSearchSpan();
  [[nodiscard]] int maxSourceIndexForBlock(int blockStartFrame) const;
  float sampleAt(size_t channel, int frameIndex) const;
  /// @brief sampleAt() for @p frames in a row: silence before the first input frame, and the last one
  /// held after it.
  void readInput(size_t channel, int frameIndex, float *output, size_t frames) const;
  void fillBlock(std::vector<std::vector<float>> &block, int frameIndex) const;
  void updateOutputTime(float playbackRate, double timeChange);
  void removeOldInputFrames(float playbackRate);
  void compactInputQueue(size_t synthesisFramesToRemove, float playbackRate);
};

} // namespace audioapi::dsp
