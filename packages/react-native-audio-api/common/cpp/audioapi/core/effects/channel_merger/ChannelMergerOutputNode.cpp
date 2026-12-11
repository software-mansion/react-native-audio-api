#include <audioapi/core/effects/channel_merger/ChannelMergerOutputNode.h>
#include <audioapi/core/types/NodeOptions.h>

#include <memory>
#include <vector>

namespace audioapi {

ChannelMergerOutputNode::ChannelMergerOutputNode(float sampleRate, int numberOfChannels)
    : AudioNode(sampleRate, ChannelMergerOutputOptions(numberOfChannels)) {}

void ChannelMergerOutputNode::processInputs(
    const RenderQuantum & /*quantum*/,
    const std::vector<const DSPAudioBuffer *> & /*inputs*/) {
  // Intentionally empty: the bus (this node's output buffer) is filled by the
  // input nodes, which are guaranteed to run earlier in the topological order.
  // Zeroing or summing here would clobber that data.
}

void ChannelMergerOutputNode::processNode(const RenderQuantum & /*quantum*/) {}

} // namespace audioapi
