#pragma once

#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/RenderQuantum.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

namespace audioapi {

/// @brief Shared processing contract for direct and computed audio parameters.
///
/// Enforces the shared @c processKRateParam / @c processARateParam contract and
/// owns the nominal range, the a-rate output buffer, and the per-quantum
/// memoization state. Clamping to <tt>[minValue_, maxValue_]</tt> and caching
/// happen through @c finalizeKRate / @c finalizeARate so subclasses never
/// duplicate that logic.
///
/// @note Idempotent process: each param remembers the quantum it was last
/// processed for, separately for k-rate and a-rate. A repeated call for the
/// same quantum returns the cached result without re-consuming modulation, so
/// callers need not coordinate who processes whom within a render quantum.
class GeneralizedAudioParam {
 public:
  explicit GeneralizedAudioParam(float minValue, float maxValue, float sampleRate);

  virtual ~GeneralizedAudioParam() = default;

  [[nodiscard]] float getMinValue() const noexcept {
    return minValue_;
  }

  [[nodiscard]] float getMaxValue() const noexcept {
    return maxValue_;
  }

  /// @note Audio Thread only
  /// @brief Materialize (or return cached) this quantum's k-rate value.
  virtual float processKRateParam(const RenderQuantum &quantum) = 0;

  /// @note Audio Thread only
  /// @brief Materialize (or return cached) the a-rate values of the quantum in @c outputBuffer_.
  virtual std::shared_ptr<DSPAudioBuffer> processARateParam(const RenderQuantum &quantum) = 0;

 protected:
  [[nodiscard]] bool kRateCacheHit(const RenderQuantum &quantum) const noexcept {
    return processedKRateFrame_ == quantum.startFrame;
  }

  [[nodiscard]] bool aRateCacheHit(const RenderQuantum &quantum) const noexcept {
    return processedARateKey_ == std::pair(quantum.frames, quantum.startFrame);
  }

  [[nodiscard]] float clampToNominalRange(float raw) const noexcept {
    return std::clamp(raw, minValue_, maxValue_);
  }

  float finalizeKRate(float raw, const RenderQuantum &quantum) noexcept {
    cachedKRateValue_ = clampToNominalRange(raw);
    processedKRateFrame_ = quantum.startFrame;
    return cachedKRateValue_;
  }

  void finalizeARate(const RenderQuantum &quantum);

 protected:
  float minValue_;
  float maxValue_;
  float cachedKRateValue_ = 0.0f;

  // Separate cache keys: k-rate by the quantum's start frame; a-rate by (frames, start frame).
  std::optional<size_t> processedKRateFrame_;
  std::optional<std::pair<int, size_t>> processedARateKey_;

  std::shared_ptr<DSPAudioBuffer> outputBuffer_;
};

} // namespace audioapi
