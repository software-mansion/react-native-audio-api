#pragma once

#include <audioapi/core/AudioParam.h>
#include <audioapi/core/CompositeAudioParam.hpp>
#include <audioapi/core/effects/PeriodicWave.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/types/OscillatorType.h>
#include <audioapi/core/utils/Constants.h>

#include <cmath>
#include <memory>

namespace audioapi {

struct OscillatorOptions;

/// @see https://webaudio.github.io/web-audio-api/#computedoscfrequency
inline float combineOscFrequency(float frequency, float detune) {
  return frequency * (detune == 0.0f ? 1.0f : exp2f(detune * CENTS_TO_RATIO));
}

class OscillatorNode : public AudioScheduledSourceNode {
 public:
  explicit OscillatorNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const OscillatorOptions &options);

  [[nodiscard]] std::shared_ptr<AudioParam> getFrequencyParam() const;
  [[nodiscard]] std::shared_ptr<AudioParam> getDetuneParam() const;

  /// @note Audio Thread only
  /// @param basicWave `getBasicWaveForm(type)` of the context, fetched on the JS thread.
  /// @note Audio Thread only: an audio event, given the context it runs for.
  void
  setType(BaseAudioContext &context, OscillatorType type, std::shared_ptr<PeriodicWave> basicWave);

  /// @note Audio Thread only: an audio event, given the context it runs for.
  void setPeriodicWave(BaseAudioContext &context, std::shared_ptr<PeriodicWave> periodicWave);

 protected:
  void processNode(BaseAudioContext &context, int framesToProcess) override;

 private:
  std::shared_ptr<AudioParam> frequencyParam_;
  std::shared_ptr<AudioParam> detuneParam_;
  std::shared_ptr<CompositeAudioParam<combineOscFrequency>> computedFrequencyParam_;
  OscillatorType type_;
  // Match Chromium: accumulate phase in double so +/- frequency stay
  // phase-accurate over a quantum (float drifts enough to fail WPT).
  double phase_ = 0.0;
  std::shared_ptr<PeriodicWave> periodicWave_;

  void replacePeriodicWave(BaseAudioContext &context, std::shared_ptr<PeriodicWave> periodicWave);
};
} // namespace audioapi
