#include <audioworklets/core/WorkletProcessingNode.h>

#include <jsi/jsi.h>

#include <memory>
#include <utility>

namespace audioworklets {

WorkletProcessingNode::WorkletProcessingNode(
    const std::shared_ptr<audioapi::BaseAudioContext> &context,
    AudioWorkletsRunner &&workletRunner)
    : audioapi::AudioNode(context->getSampleRate()), workletRunner_(std::move(workletRunner)) {
  const auto frameCount = audioapi::RENDER_QUANTUM_SIZE;
  const auto channelCount = static_cast<size_t>(audioapi::MAX_CHANNEL_COUNT);

  inputChannelViews_ = workletRunner_.createChannelViews(frameCount, channelCount);
  outputChannelViews_ = workletRunner_.createChannelViews(frameCount, channelCount);
}

WorkletProcessingNode::~WorkletProcessingNode() {
  if (inputChannelViews_ != nullptr) {
    inputChannelViews_->releaseJsValues();
  }
  if (outputChannelViews_ != nullptr) {
    outputChannelViews_->releaseJsValues();
  }
}

void WorkletProcessingNode::processNode(const audioapi::RenderQuantum &quantum) {
  if (inputChannelViews_ == nullptr || outputChannelViews_ == nullptr || quantum.frames <= 0) {
    return;
  }

  const size_t inputChannelCount = getInputBuffer()->getNumberOfChannels();
  const size_t outputChannelCount = getOutputBuffer()->getNumberOfChannels();

  if (inputChannelCount == 0 || outputChannelCount == 0) {
    return;
  }

  for (size_t ch = 0; ch < inputChannelCount; ++ch) {
    inputChannelViews_->channelBuffer(ch)->copy(
        *getInputBuffer()->getChannel(ch), 0, 0, quantum.frames);
  }

  const jsi::Value *inputData = inputChannelViews_->channelsArray(inputChannelCount);
  const jsi::Value *outputData = outputChannelViews_->channelsArray(outputChannelCount);
  if (inputData == nullptr || outputData == nullptr || !workletRunner_.isActive()) {
    for (size_t ch = 0; ch < outputChannelCount; ++ch) {
      getOutputBuffer()->getChannel(ch)->zero(0, quantum.frames);
    }
    return;
  }

  workletRunner_.callUnsafe(
      *inputData,
      *outputData,
      jsi::Value(static_cast<int>(inputChannelCount)),
      jsi::Value(static_cast<int>(outputChannelCount)),
      jsi::Value(quantum.frames),
      jsi::Value(quantum.startTime));

  for (size_t ch = 0; ch < outputChannelCount; ++ch) {
    getOutputBuffer()->getChannel(ch)->copy(
        *outputChannelViews_->channelBuffer(ch), 0, 0, quantum.frames);
  }
}

} // namespace audioworklets
