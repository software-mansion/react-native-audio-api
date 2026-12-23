#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/AudioNode.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/dsp/Convolver.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <memory>
#include <vector>

#include <audioapi/utils/concurrency/ThreadPool.hpp>

static constexpr int GAIN_CALIBRATION =
    -58; // magic number so that processed signal and dry signal have roughly the same volume
static constexpr float MIN_IR_POWER = 0.000125;

namespace audioapi {

struct ConvolverOptions;

class ConvolverNode : public AudioNode {
 public:
  explicit ConvolverNode(float sampleRate, const ConvolverOptions &options);

  /// @param threadPool The context-owned pool
  /// @param disposer Destroys the replaced impulse response and convolvers off the audio thread.
  /// @note Audio Thread only
  void setBuffer(
      const std::shared_ptr<AudioBuffer> &buffer,
      std::vector<std::shared_ptr<dsp::Convolver>> convolvers,
      const std::shared_ptr<ConvolverThreadPool> &threadPool,
      const std::shared_ptr<DSPAudioBuffer> &internalBuffer,
      const std::shared_ptr<DSPAudioBuffer> &intermediateBuffer,
      float scaleFactor,
      Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  float calculateNormalizationScale(const std::shared_ptr<AudioBuffer> &buffer) const;

 protected:
  void processNode(const RenderQuantum &quantum) override;

  /// @brief Tail length equals the impulse-response length in frames. A
  /// freshly loaded IR makes the convolver ring for at least its own length
  /// after the input goes silent.
  /// @note Audio Thread only.
  [[nodiscard]] int computeTailFrames() const override;

 private:
  const float gainCalibrationSampleRate_;
  size_t internalBufferIndex_;
  float scaleFactor_;
  std::shared_ptr<DSPAudioBuffer> intermediateBuffer_;

  // impulse response buffer
  std::shared_ptr<AudioBuffer> buffer_;
  // buffer to hold internal processed data
  std::shared_ptr<DSPAudioBuffer> internalBuffer_;
  // vectors of convolvers, one per channel
  std::vector<std::shared_ptr<dsp::Convolver>> convolvers_;
  std::shared_ptr<ConvolverThreadPool> threadPool_;
  std::array<int, 4> inputChannelMap_;
  std::array<int, 4> outputChannelMap_;

  void performConvolution(const std::shared_ptr<DSPAudioBuffer> &processingBuffer);

  /// @brief Hands each convolver's next tail block to the pool. Tasks own their convolver
  /// through a shared_ptr, so a node released mid-flight cannot leave a dangling read.
  /// @note Audio Thread only. Never waits for the pool, not even on a full queue.
  void scheduleTails();
};

} // namespace audioapi
