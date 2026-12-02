#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/dsp/VectorMath.h>
#include <audioapi/types/NodeOptions.h>
#include <audioapi/utils/AudioArray.hpp>

#include <cassert>
#include <memory>
#include <optional>

namespace audioapi {

GainNode::GainNode(const std::shared_ptr<BaseAudioContext> &context, const GainOptions &options)
    : AudioNode(context, options),
      gainParam_(
          std::make_shared<AudioParam>(
              options.gain,
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context)) {}

std::shared_ptr<AudioParam> GainNode::getGainParam() const {
  return gainParam_;
}

void GainNode::processNode(const RenderQuantum &quantum) {
  const int framesToProcess = quantum.framesToProcess;
  if (std::optional<float> gain = gainParam_->settledValueAt(quantum)) {
    if (*gain == 1.0f) {
      return;
    }
    for (size_t i = 0; i < audioBuffer_->getNumberOfChannels(); i++) {
      auto *channel = audioBuffer_->getChannel(i);
      assert(static_cast<size_t>(framesToProcess) <= channel->getSize());
      dsp::multiplyByScalar(channel->begin(), *gain, channel->begin(), framesToProcess);
    }
    return;
  }

  auto gainParamValues = gainParam_->processARateParam(quantum);
  auto *gainValues = gainParamValues->getChannel(0);

  for (size_t i = 0; i < audioBuffer_->getNumberOfChannels(); i++) {
    auto *channel = audioBuffer_->getChannel(i);
    channel->multiply(*gainValues, framesToProcess);
  }
}

} // namespace audioapi
