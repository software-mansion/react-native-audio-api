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

#include <audioapi/core/effects/PeriodicWave.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/VectorMath.h>
#include <audioapi/utils/Constants.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

// NOLINTBEGIN(readability-magic-numbers, cppcoreguidelines-avoid-magic-numbers)

namespace audioapi {
PeriodicWave::PeriodicWave(float sampleRate, bool disableNormalization)
    : sampleRate_(sampleRate),
      numberOfRanges_(
          static_cast<int>(
              std::round(NumberOfOctaveBands * log2f(static_cast<float>(getPeriodicWaveSize()))))),
      lowestFundamentalFrequency_(
          static_cast<float>(sampleRate_ / 2) / static_cast<float>(getMaxNumberOfPartials())),
      scale_(static_cast<float>(getPeriodicWaveSize()) / sampleRate_),
      disableNormalization_(disableNormalization) {
  bandLimitedTables_ =
      std::make_unique<DSPAudioBuffer>(getPeriodicWaveSize(), numberOfRanges_, sampleRate_);

  fft_ = std::make_unique<dsp::FFT>(getPeriodicWaveSize());
}

PeriodicWave::PeriodicWave(
    float sampleRate,
    audioapi::OscillatorType type,
    bool disableNormalization)
    : PeriodicWave(sampleRate, disableNormalization) {
  this->generateBasicWaveForm(type);
}

PeriodicWave::PeriodicWave(
    float sampleRate,
    const std::vector<std::complex<float>> &complexData,
    int length,
    bool disableNormalization)
    : PeriodicWave(sampleRate, disableNormalization) {
  createBandLimitedTables(complexData, length);
}

float PeriodicWave::getScale() const {
  return scale_;
}

int PeriodicWave::getMaxNumberOfPartials() const {
  return getPeriodicWaveSize() / 2;
}

int PeriodicWave::getNumberOfPartialsPerRange(int rangeIndex) const {
  // Number of cents below nyquist where we cull partials.
  auto centsToCull = static_cast<float>(rangeIndex) * CentsPerRange;

  // A value from 0 -> 1 representing what fraction of the partials to keep.
  auto cullingScale = std::pow(2, -centsToCull / CENTS_PER_OCTAVE);

  // The very top range will have all the partials culled.
  int numberOfPartials =
      static_cast<int>(static_cast<float>(getMaxNumberOfPartials()) * cullingScale);

  return numberOfPartials;
}

void PeriodicWave::generateBasicWaveForm(OscillatorType type) {
  auto fftSize = getPeriodicWaveSize();
  /*
   * For real-valued time-domain signals, the FFT outputs a Hermitian symmetric
   * sequence (where the positive frequencies are the complex conjugate of the
   * negative ones). This symmetry implies that real signals have mirrored
   * frequency components. In such scenarios, all 'real' frequency information
   * is contained in the first half of the transform, and altering parts such as
   * real and imaginary can finely shape which harmonic content is retained or
   * discarded.
   */

  auto halfSize = fftSize / 2;
  auto complexData = std::vector<std::complex<float>>(halfSize);

  for (int i = 1; i < halfSize; i++) {
    // All waveforms are odd functions with a positive slope at time 0.
    // Hence the coefficients for cos() are always 0.

    // Formulas for Fourier coefficients:
    // https://mathworld.wolfram.com/FourierSeries.html

    // Coefficient for sin()
    float coeff{};

    auto piFactor = 1.0f / (PI * static_cast<float>(i));

    switch (type) {
      case OscillatorType::SINE:
        coeff = (i == 1) ? 1.0f : 0.0f;
        break;
      case OscillatorType::SQUARE:
        // https://mathworld.wolfram.com/FourierSeriesSquareWave.html
        coeff = ((i & 1) == 1) ? 4 * piFactor : 0.0f;
        break;
      case OscillatorType::SAWTOOTH:
        // https://mathworld.wolfram.com/FourierSeriesSawtoothWave.html - our
        // Function differs from this one, but coefficients calculation looks
        // similar. our function - f(x) = 2(x / (2 * pi) - floor(x / (2 * pi) +
        // 0.5)));
        // https://www.wolframalpha.com/input?i=2%28x+%2F+%282+*+pi%29+-+floor%28x+%2F+%282+*+pi%29+%2B+0.5%29%29%29%3B
        coeff = 2 * piFactor * ((i & 1) == 1 ? 1.0f : -1.0f);
        break;
      case OscillatorType::TRIANGLE:
        // https://mathworld.wolfram.com/FourierSeriesTriangleWave.html
        if ((i & 1) == 1) {
          coeff = 8.0f * piFactor * piFactor * ((i & 3) == 1 ? 1.0f : -1.0f);
        } else {
          coeff = 0.0f;
        }
        break;
      case OscillatorType::CUSTOM:
        throw std::invalid_argument("Custom waveforms are not supported.");
    }

    complexData[i] = std::complex<float>(0.0f, coeff);
  }

  createBandLimitedTables(complexData, halfSize);
}

void PeriodicWave::createBandLimitedTables(
    const std::vector<std::complex<float>> &complexData,
    int size) {
  float normalizationFactor = 0.5f;

  auto fftSize = getPeriodicWaveSize();
  auto halfSize = fftSize / 2;

  size = std::min(size, halfSize);

  for (int rangeIndex = 0; rangeIndex < numberOfRanges_; rangeIndex++) {
    auto complexFFTData = std::vector<std::complex<float>>(halfSize);

    // Find the starting partial where we should start culling.
    // We need to clear out the highest frequencies to band-limit the waveform.
    auto numberOfPartials = getNumberOfPartialsPerRange(rangeIndex);

    // Copy frequency data into the FFT frame. Partial index 0 is DC; partial 1
    // is the fundamental. Culling starts at partial (numberOfPartials + 1)
    for (int i = 0; i < size; i++) {
      complexFFTData[i] = {
          complexData[i].real() * static_cast<float>(fftSize),
          complexData[i].imag() * -static_cast<float>(fftSize)};
    }

    const int cullFromIndex = std::min(size, numberOfPartials + 1);
    for (int i = cullFromIndex; i < halfSize; i++) {
      complexFFTData[i] = std::complex<float>(0.0f, 0.0f);
    }

    // Zero out the DC and nquist components.
    complexFFTData[0] = {0.0f, 0.0f};

    auto *channel = bandLimitedTables_->getChannel(rangeIndex);

    // Perform the inverse FFT to get the time domain representation of the
    // band-limited waveform.
    fft_->doInverseFFT(complexFFTData, *channel);

    if (!disableNormalization_ && rangeIndex == 0) {
      float maxValue = channel->getMaxAbsValue();
      if (maxValue != 0) {
        normalizationFactor = 1.0f / maxValue;
      }
    }

    channel->scale(normalizationFactor);
  }
}
} // namespace audioapi

// NOLINTEND(readability-magic-numbers, cppcoreguidelines-avoid-magic-numbers)
