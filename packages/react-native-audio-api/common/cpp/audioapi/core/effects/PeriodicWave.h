/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/types/OscillatorType.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/dsp/FFT.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

namespace audioapi {

struct WaveTableSource {
  const DSPAudioArray *lower;
  const DSPAudioArray *higher;
  float interpolationFactor;
};

class PeriodicWave {
 public:
  explicit PeriodicWave(float sampleRate, OscillatorType type, bool disableNormalization);
  explicit PeriodicWave(
      float sampleRate,
      const std::vector<std::complex<float>>
          &complexData, // NOLINT(readability-avoid-const-params-in-decls)
      int length,
      bool disableNormalization);

  [[nodiscard]] int getPeriodicWaveSize() const;
  [[nodiscard]] float getScale() const;

  /// Picks the band-limited tables for a frequency. Costs a log2f, so callers keep the result
  /// while the frequency stays the same.
  [[nodiscard]] WaveTableSource getWaveDataForFundamentalFrequency(
      float fundamentalFrequency) const;

  /// @param phase In table samples. May lie outside the table, on either side.
  [[nodiscard]] float getSample(const WaveTableSource &source, double phase, float phaseIncrement)
      const;

 private:
  static constexpr unsigned NumberOfOctaveBands = 3;
  static constexpr float CentsPerRange = static_cast<float>(CENTS_PER_OCTAVE) / NumberOfOctaveBands;
  static constexpr float interpolate2Point = 0.3f;
  static constexpr float interpolate3Point = 0.16f;

  explicit PeriodicWave(float sampleRate, bool disableNormalization);

  // Partial is any frequency component of a sound.
  // Both harmonics(fundamentalFrequency * k)  and overtones are partials.
  [[nodiscard]] int getMaxNumberOfPartials() const;

  // Returns the number of partials to keep for a given range.
  // Controlling the number of partials in each range allows for a more
  // efficient representation of the waveform and prevents aliasing.
  [[nodiscard]] int getNumberOfPartialsPerRange(int rangeIndex) const;

  // This function generates real and imaginary parts of the waveTable,
  // real and imaginary arrays represent the coefficients of the harmonic
  // components in the frequency domain, specifically as part of a complex
  // representation used by Fourier Transform methods to describe signals.
  void generateBasicWaveForm(OscillatorType type);

  // This function creates band-limited tables for the given real and
  // imaginary data. The tables are created for each range of the partials.
  // The higher frequencies are culled to band-limit the waveform.
  // For each range, the inverse FFT is performed to get the time domain
  // representation of the band-limited waveform.
  void createBandLimitedTables(
      const std::vector<std::complex<float>> &complexData,
      int size); // NOLINT(readability-avoid-const-params-in-decls)

  // This function performs interpolation between the lower and higher range
  // data based on the interpolation factor and current buffer index. Type of
  // interpolation is determined by the phase increment. Returns the
  // interpolated sample.
  [[nodiscard]] float doInterpolation(
      double phase,
      float phaseIncrement,
      float waveTableInterpolationFactor,
      const DSPAudioArray &lowerWaveData,
      const DSPAudioArray &higherWaveData) const;

  // determines the time resolution of the waveform.
  float sampleRate_;
  // determines number of frequency segments (or bands) the signal is divided.
  int numberOfRanges_;
  // the lowest frequency (in hertz) where playback will include all of the
  // partials.
  float lowestFundamentalFrequency_;
  // scaling factor used to adjust size of period of waveform to the sample
  // rate.
  float scale_;
  // array of band-limited waveforms.
  std::unique_ptr<DSPAudioBuffer> bandLimitedTables_;
  std::unique_ptr<dsp::FFT> fft_;
  // if true, the waveTable is not normalized.
  bool disableNormalization_;
};

// The lookup is defined here so that it inlines into the oscillator's loop, which calls it for
// every sample.
// NOLINTBEGIN(readability-magic-numbers, cppcoreguidelines-avoid-magic-numbers)

inline int PeriodicWave::getPeriodicWaveSize() const {
  if (sampleRate_ <= 24000) {
    return 2048;
  }

  if (sampleRate_ <= 88200) {
    return 4096;
  }

  return 16384;
}

inline WaveTableSource PeriodicWave::getWaveDataForFundamentalFrequency(
    float fundamentalFrequency) const {
  // negative frequencies are allowed and will be treated as positive.
  fundamentalFrequency = std::fabs(fundamentalFrequency);

  // calculating lower and higher range index for the given fundamental
  // frequency.
  float ratio =
      fundamentalFrequency > 0 ? fundamentalFrequency / lowestFundamentalFrequency_ : 0.5f;
  float centsAboveLowestFrequency = log2f(ratio) * CENTS_PER_OCTAVE;

  float pitchRange = 1 + centsAboveLowestFrequency / CentsPerRange;

  pitchRange = std::clamp(pitchRange, 0.0f, static_cast<float>(numberOfRanges_ - 1));

  int lowerRangeIndex = static_cast<int>(pitchRange);
  int higherRangeIndex =
      lowerRangeIndex < numberOfRanges_ - 1 ? lowerRangeIndex + 1 : lowerRangeIndex;

  // get the wave data for the lower and higher range index.
  // calculate the interpolation factor between the lower and higher range data.
  return {
      .lower = bandLimitedTables_->getChannel(lowerRangeIndex),
      .higher = bandLimitedTables_->getChannel(higherRangeIndex),
      .interpolationFactor = pitchRange - static_cast<float>(lowerRangeIndex),
  };
}

inline float
PeriodicWave::getSample(const WaveTableSource &source, double phase, float phaseIncrement) const {
  return doInterpolation(
      phase, phaseIncrement, source.interpolationFactor, *source.lower, *source.higher);
}

inline float PeriodicWave::doInterpolation(
    double phase,
    float phaseIncrement,
    float waveTableInterpolationFactor,
    const DSPAudioArray &lowerWaveData,
    const DSPAudioArray &higherWaveData) const {
  float lowerWaveDataSample = 0;
  float higherWaveDataSample = 0;

  // We use linear, 3-point Lagrange, or 5-point Lagrange interpolation based on
  // the value of phase increment. https://dlmf.nist.gov/3.3#ii

  const auto index = static_cast<int>(std::floor(phase));
  const auto factor = static_cast<float>(phase - static_cast<double>(index));

  // Use |phaseIncrement| so negative frequencies select the same
  // interpolation method as their positive counterparts.
  const float absPhaseIncrement = std::fabs(phaseIncrement);

  if (absPhaseIncrement >= interpolate2Point) { // linear interpolation
    auto indices = std::array<unsigned, 2>{};
    indices[0] = (index + 0) & static_cast<unsigned>(getPeriodicWaveSize() - 1);
    indices[1] = (index + 1) & static_cast<unsigned>(getPeriodicWaveSize() - 1);

    lowerWaveDataSample =
        dsp::linearInterpolate(lowerWaveData[indices[0]], lowerWaveData[indices[1]], factor);
    higherWaveDataSample =
        dsp::linearInterpolate(higherWaveData[indices[0]], higherWaveData[indices[1]], factor);
  } else if (absPhaseIncrement >= interpolate3Point) { // 3-point Lagrange
                                                       // interpolation
    auto indices = std::array<unsigned, 3>{};

    for (int i = 0; i < 3; i++) {
      indices[i] = (index + i - 1) & (getPeriodicWaveSize() - 1);
    }

    auto A = std::array<float, 3>{};

    A[0] = factor * (factor - 1) / 2;
    A[1] = 1 - factor * factor;
    A[2] = factor * (factor + 1) / 2;

    for (int i = 0; i < 3; i++) {
      lowerWaveDataSample += lowerWaveData[indices[i]] * A[i];
      higherWaveDataSample += higherWaveData[indices[i]] * A[i];
    }
  } else { // 5-point Lagrange interpolation
    auto indices = std::array<int, 5>{};

    for (int i = 0; i < 5; i++) {
      indices[i] = (index + i - 2) & (getPeriodicWaveSize() - 1);
    }

    auto A = std::array<float, 5>{};

    A[0] = factor * (factor * factor - 1) * (factor - 2) / 24;
    A[1] = -factor * (factor - 1) * (factor * factor - 4) / 6;
    A[2] = (factor * factor - 1) * (factor * factor - 4) / 4;
    A[3] = -factor * (factor + 1) * (factor * factor - 4) / 6;
    A[4] = factor * (factor * factor - 1) * (factor + 2) / 24;

    for (int i = 0; i < 5; i++) {
      lowerWaveDataSample += lowerWaveData[indices[i]] * A[i];
      higherWaveDataSample += higherWaveData[indices[i]] * A[i];
    }
  }

  return dsp::linearInterpolate(
      lowerWaveDataSample, higherWaveDataSample, waveTableInterpolationFactor);
}

// NOLINTEND(readability-magic-numbers, cppcoreguidelines-avoid-magic-numbers)
} // namespace audioapi
