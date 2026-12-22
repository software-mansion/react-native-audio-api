#pragma once

#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/AudioNode.h>
#include <audioapi/core/graph/Disposer.hpp>
#include <audioapi/core/types/OverSampleType.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/WaveShaper.h>

#include <memory>
#include <utility>
#include <vector>

namespace audioapi {

struct WaveShaperOptions;

/// @brief Pre-built oversample state shipped from the JS thread to the audio
/// thread. Heap-allocated once on the JS thread; the audio event lambda only
/// captures the 8-byte `unique_ptr<OversampleUpdate>`, which fits within the
/// disposer payload and the FatFunction inline storage.
struct OversampleUpdate {
  OverSampleType type = OverSampleType::OVERSAMPLE_NONE;
  std::vector<std::pair<dsp::SingleChannelResamplerPtr, dsp::SingleChannelResamplerPtr>> pairs;
};

class WaveShaperNode : public AudioNode {
 public:
  explicit WaveShaperNode(float sampleRate, const WaveShaperOptions &options);

  /// @note Audio Thread only. Takes ownership of pre-built resamplers and
  /// disposes any previous ones via the supplied disposer.
  void setOversample(
      std::unique_ptr<OversampleUpdate> update,
      graph::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  /// @note Audio Thread only. JS may already have released the old curve, so the disposer, not
  /// the audio thread, drops its last reference.
  void setCurve(
      std::shared_ptr<AudioArray> curve,
      graph::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

 protected:
  void processNode(const RenderQuantum &quantum) override;

 private:
  OverSampleType oversample_;
  std::shared_ptr<AudioArray> curve_;

  std::vector<std::unique_ptr<dsp::WaveShaper>> waveShapers_;
};

} // namespace audioapi
