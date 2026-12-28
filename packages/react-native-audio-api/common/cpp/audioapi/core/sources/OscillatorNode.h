#pragma once

#include <audioapi/core/effects/PeriodicWave.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/param/CompositeAudioParam.hpp>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/types/OscillatorType.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <cmath>
#include <memory>

namespace audioapi {

struct OscillatorOptions;

/// @see https://webaudio.github.io/web-audio-api/#computedoscfrequency
inline float combineOscFrequency(float frequency, float detune) {
  if (detune == 0.0f) [[likely]] {
    return frequency;
  }
  return frequency * exp2f(detune * CENTS_TO_RATIO);
}

class OscillatorNode : public AudioScheduledSourceNode {
 public:
  explicit OscillatorNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const OscillatorOptions &options);

  [[nodiscard]] std::shared_ptr<AudioParam> getFrequencyParam() const;
  [[nodiscard]] std::shared_ptr<AudioParam> getDetuneParam() const;

  /// @param basicWave `getBasicWaveForm(type)` of the context, fetched on the JS thread.
  /// @param disposer Destroys the replaced wave off the audio thread.
  /// @note Audio Thread only
  void setType(
      OscillatorType type,
      std::shared_ptr<PeriodicWave> basicWave,
      Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  /// @param disposer Destroys the replaced wave off the audio thread.
  /// @note Audio Thread only
  void setPeriodicWave(
      std::shared_ptr<PeriodicWave> periodicWave,
      Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

 protected:
  void processNode(const RenderQuantum &quantum) override;

 private:
  std::shared_ptr<AudioParam> frequencyParam_;
  std::shared_ptr<AudioParam> detuneParam_;
  std::shared_ptr<CompositeAudioParam<combineOscFrequency>> computedFrequencyParam_;
  OscillatorType type_;
  // Match Chromium: accumulate phase in double so +/- frequency stay
  // phase-accurate over a quantum (float drifts enough to fail WPT).
  double phase_ = 0.0;
  std::shared_ptr<PeriodicWave> periodicWave_;

  void replacePeriodicWave(
      std::shared_ptr<PeriodicWave> periodicWave,
      Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);
};
} // namespace audioapi
