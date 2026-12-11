#pragma once

#include <audioapi/core/utils/Constants.h>
#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Sample rate converter designed by Aleksey Vaneev of Voxengo on MIT license
#include "CDSPResampler.h"

namespace r8b {

/// Input-rate zero frames pushed per step to flush the output r8brain holds back.
constexpr int DRAIN_STEP_FRAMES = 256;

class BaseResampler {
 public:
  BaseResampler(const BaseResampler &) = delete;
  BaseResampler &operator=(const BaseResampler &) = delete;
  BaseResampler(BaseResampler &&) noexcept = default;
  BaseResampler &operator=(BaseResampler &&) noexcept = default;
  virtual ~BaseResampler() = default;

  /** @return Maximum number of output samples per channel for one process() call (for the maxInLen passed to the constructor). */
  [[nodiscard]] int getMaxOutLen() const {
    if (resamplers_.empty()) {
      return 0;
    }
    return resamplers_[0]->getMaxOutLen(0);
  }

  /// Steps of DRAIN_STEP_FRAMES silence that flush everything r8brain holds back. Its input
  /// latency grows with the downsampling ratio (about 1700 frames at 44.1 -> 48 kHz, 57000 at
  /// 192 -> 8 kHz), so a fixed bound drops the tail at high ratios. Two steps of slack cover the
  /// partial steps at either end.
  /** Output frames that @p inputFrames of input come to: round(inputFrames × dst / src). */
  [[nodiscard]] int64_t outputFramesFor(int64_t inputFrames) const {
    return static_cast<int64_t>(
        std::llround(static_cast<double>(inputFrames) * dstRate_ / srcRate_));
  }

  [[nodiscard]] int getDrainSteps() const {
    if (resamplers_.empty()) {
      return 0;
    }
    const int heldBackInputFrames = resamplers_[0]->getInLenBeforeOutPos(0);
    return (heldBackInputFrames + DRAIN_STEP_FRAMES - 1) / DRAIN_STEP_FRAMES + 2;
  }

 private:
  std::vector<std::unique_ptr<CDSPResampler24>> resamplers_;
  std::vector<std::vector<double>> inputBuffers_;
  double srcRate_ = 0.0;
  double dstRate_ = 0.0;

 protected:
  static constexpr int DEFAULT_MAX_IN_LEN = 2048;

  BaseResampler(
      double srcRate,
      double dstRate,
      int numChannels,
      int maxInLen = DEFAULT_MAX_IN_LEN)
      : srcRate_(srcRate), dstRate_(dstRate) {
    resamplers_.reserve(static_cast<size_t>(numChannels));
    inputBuffers_.reserve(static_cast<size_t>(numChannels));
    for (int i = 0; i < numChannels; ++i) {
      resamplers_.emplace_back(std::make_unique<CDSPResampler24>(srcRate, dstRate, maxInLen));
      inputBuffers_.emplace_back(static_cast<size_t>(maxInLen));
    }
  }

  // Allocation-free: callers pass raw pointer arrays so the resampler can be
  // driven from real-time / audio threads without heap traffic per call.
  int process(const float *const *input, int l, float *const *output) {
    int outLen = 0;
    const size_t numChannels = resamplers_.size();

    for (size_t i = 0; i < numChannels; ++i) {
      const float *__restrict inData = input[i];
      double *__restrict bufData = inputBuffers_[i].data();

      for (int j = 0; j < l; ++j) {
        bufData[j] = static_cast<double>(inData[j]);
      }

      double *outPtr = nullptr;
      const int currentOutLen = resamplers_[i]->process(bufData, l, outPtr);
      outLen = currentOutLen;

      if (currentOutLen > 0 && outPtr != nullptr) {
        const double *__restrict resampledData = outPtr;
        float *__restrict outData = output[i];

        for (int j = 0; j < currentOutLen; ++j) {
          outData[j] = static_cast<float>(resampledData[j]);
        }
      }
    }

    return outLen;
  }
};

class MultiChannelResampler : public BaseResampler {
 public:
  MultiChannelResampler(
      double srcRate,
      double dstRate,
      int numChannels,
      int maxInLen = DEFAULT_MAX_IN_LEN)
      : BaseResampler(srcRate, dstRate, numChannels, maxInLen) {}

  using BaseResampler::process;

  /// Flushes the output r8brain holds back after the last input: pushes @p silence (at least
  /// DRAIN_STEP_FRAMES zero frames) until the output covers all @p inputFrames fed so far.
  /// @p outputFrames counts what this resampler has emitted. Each block goes to
  /// `sink(output, frames)`, trimmed so the total is exact; a sink returning false stops it.
  template <size_t Alignment, typename Sink>
  void drain(
      const audioapi::AlignedAudioBuffer<Alignment> &silence,
      audioapi::AlignedAudioBuffer<Alignment> &output,
      int64_t inputFrames,
      int64_t &outputFrames,
      Sink &&sink) {
    const int64_t expectedOutputFrames = outputFramesFor(inputFrames);
    const int drainSteps = getDrainSteps();
    for (int step = 0; step < drainSteps && outputFrames < expectedOutputFrames; ++step) {
      const int produced = process(silence, DRAIN_STEP_FRAMES, output);
      if (produced <= 0) {
        continue;
      }
      const auto take =
          static_cast<int>(std::min<int64_t>(produced, expectedOutputFrames - outputFrames));
      outputFrames += produced;
      if (!sink(output, take)) {
        return;
      }
    }
  }

  template <size_t Alignment>
  int process(
      const audioapi::AlignedAudioBuffer<Alignment> &input,
      int length,
      audioapi::AlignedAudioBuffer<Alignment> &output) {
    return process(input, 0, length, output);
  }

  /// Resamples @p length frames of @p input, starting at frame @p inputStart, into @p output.
  template <size_t Alignment>
  int process(
      const audioapi::AlignedAudioBuffer<Alignment> &input,
      size_t inputStart,
      int length,
      audioapi::AlignedAudioBuffer<Alignment> &output) {
    const size_t numChannels = input.getNumberOfChannels();
    std::array<const float *, audioapi::MAX_CHANNEL_COUNT> inputPtrs{};
    std::array<float *, audioapi::MAX_CHANNEL_COUNT> outputPtrs{};
    for (size_t i = 0; i < numChannels; ++i) {
      inputPtrs[i] = input.getChannel(i)->begin() + inputStart;
      outputPtrs[i] = output.getChannel(i)->begin();
    }
    return BaseResampler::process(inputPtrs.data(), length, outputPtrs.data());
  }
};

class SingleChannelResampler : public BaseResampler {
 public:
  SingleChannelResampler(double srcRate, double dstRate, int maxInLen = DEFAULT_MAX_IN_LEN)
      : BaseResampler(srcRate, dstRate, 1, maxInLen) {}

  template <size_t Alignment>
  int process(
      const audioapi::AlignedAudioArray<Alignment> &input,
      int length,
      audioapi::AlignedAudioArray<Alignment> &output) {
    std::array<const float *, 1> inputPtrs{input.begin()};
    std::array<float *, 1> outputPtrs{output.begin()};
    return BaseResampler::process(inputPtrs.data(), length, outputPtrs.data());
  }
};

} // namespace r8b
