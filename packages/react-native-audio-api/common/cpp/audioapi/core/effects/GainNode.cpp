#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/VectorMath.h>

#include <cassert>
#include <memory>
#include <optional>

namespace audioapi {

GainNode::GainNode(float sampleRate, const GainOptions &options)
    : AudioNode(sampleRate, options),
      gainParam_(
          std::make_shared<AudioParam>(
              GainOptions::kDefaultGain,
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              sampleRate,
              options.gain)) {}

std::shared_ptr<AudioParam> GainNode::getGainParam() const {
  return gainParam_;
}

bool GainNode::processParamsOnly(const RenderQuantum &quantum) {
  gainParam_->processKRateParam(quantum);
  return true;
}

void GainNode::processNode(const RenderQuantum &quantum) {
  if (std::optional<float> gain = gainParam_->settledValueAt(quantum)) {
    if (*gain == 1.0f) {
      return;
    }
    for (size_t i = 0; i < audioBuffer_->getNumberOfChannels(); i++) {
      auto *channel = audioBuffer_->getChannel(i);
      assert(static_cast<size_t>(quantum.frames) <= channel->getSize());
      dsp::multiplyByScalar(channel->begin(), *gain, channel->begin(), quantum.frames);
    }
    return;
  }

  auto gainParamValues = gainParam_->processARateParam(quantum);
  auto *gainValues = gainParamValues->getChannel(0);

  for (size_t i = 0; i < audioBuffer_->getNumberOfChannels(); i++) {
    auto *channel = audioBuffer_->getChannel(i);
    channel->multiply(*gainValues, quantum.frames);
  }
}

} // namespace audioapi
