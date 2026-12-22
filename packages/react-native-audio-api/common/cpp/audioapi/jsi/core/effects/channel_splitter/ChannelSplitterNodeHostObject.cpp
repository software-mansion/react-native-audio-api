#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/effects/channel_splitter/ChannelSplitterInputNode.h>
#include <audioapi/core/effects/channel_splitter/ChannelSplitterOutputNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/jsi/core/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/core/effects/channel_splitter/ChannelSplitterNodeHostObject.h>

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace audioapi {

ChannelSplitterNodeHostObject::ChannelSplitterNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const ChannelSplitterOptions &options)
    : AudioNodeHostObject(
          context,
          std::make_unique<ChannelSplitterInputNode>(
              context->getSampleRate(),
              options.numberOfOutputs),
          options),
      inputNode_(typedAudioNode<ChannelSplitterInputNode>(node_)) {
  // The input node's buffer is the shared bus that each output reads from.
  auto bus = inputNode_->getOutputBuffer();

  outputControlNodes_.reserve(static_cast<size_t>(options.numberOfOutputs));
  for (int i = 0; i < options.numberOfOutputs; ++i) {
    auto outputNode = std::make_unique<ChannelSplitterOutputNode>(
        context->getSampleRate(), bus, static_cast<size_t>(i));
    auto outputControlNode = std::make_shared<graph::ControlNode>(graph_, std::move(outputNode));

    // Edge input → output, so the input (which fills the bus) is always
    // processed before every output that reads from it.
    (void)connect(*outputControlNode);

    outputControlNodes_.push_back(std::move(outputControlNode));
  }
}

std::shared_ptr<graph::ControlNode> ChannelSplitterNodeHostObject::getOutput(int outputIndex) {
  return outputControlNodes_[static_cast<size_t>(outputIndex)];
}

size_t ChannelSplitterNodeHostObject::getMemoryPressure() const {
  // Base input node buffer + one mono RQ buffer per output control node.
  return AudioNodeHostObject::getMemoryPressure() +
      outputControlNodes_.size() * RENDER_QUANTUM_SIZE * sizeof(float);
}

} // namespace audioapi
