#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/ConstantSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/AudioUtils.h>

#include <memory>

namespace audioapi {
ConstantSourceNode::ConstantSourceNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const ConstantSourceOptions &options)
    : AudioScheduledSourceNode(context, options),
      offsetParam_(
          std::make_shared<AudioParam>(
              ConstantSourceOptions::kDefaultOffset,
              MOST_NEGATIVE_SINGLE_FLOAT,
              MOST_POSITIVE_SINGLE_FLOAT,
              context->getSampleRate(),
              options.offset)) {}

std::shared_ptr<AudioParam> ConstantSourceNode::getOffsetParam() const {
  return offsetParam_;
}

bool ConstantSourceNode::processParamsOnly(const RenderQuantum &quantum) {
  offsetParam_->processKRateParam(quantum);
  return true;
}

void ConstantSourceNode::processNode(const RenderQuantum &quantum) {
  size_t startOffset = 0;
  size_t offsetLength = 0;

  updatePlaybackInfo(quantum.startFrame, audioBuffer_, quantum.frames, startOffset, offsetLength);

  if (!isPlaying() && !isStopScheduled()) {
    audioBuffer_->zero();
    return;
  }

  auto *offsetChannel = offsetParam_->processARateParam(quantum)->getChannel(0);

  for (size_t channel = 0; channel < audioBuffer_->getNumberOfChannels(); ++channel) {
    audioBuffer_->getChannel(channel)->copy(*offsetChannel, startOffset, startOffset, offsetLength);
  }

  if (isStopScheduled()) {
    handleStopScheduled();
  }
}
} // namespace audioapi
