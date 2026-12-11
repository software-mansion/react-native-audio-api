#include <audioapi/core/effects/channel_splitter/ChannelSplitterInputNode.h>
#include <audioapi/core/types/NodeOptions.h>

#include <memory>

namespace audioapi {

ChannelSplitterInputNode::ChannelSplitterInputNode(float sampleRate, int numberOfChannels)
    : AudioNode(sampleRate, ChannelSplitterInputOptions(numberOfChannels)) {}

void ChannelSplitterInputNode::processNode(const RenderQuantum &quantum) {
  // The bus (this node's output buffer) has already been filled by the base
  // processInputs (zero + discrete sum). Nothing else to do here.
  (void)quantum.frames;
}

} // namespace audioapi
