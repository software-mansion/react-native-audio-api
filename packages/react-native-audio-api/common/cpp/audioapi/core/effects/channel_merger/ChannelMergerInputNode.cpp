#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/effects/channel_merger/ChannelMergerInputNode.h>
#include <audioapi/core/types/NodeOptions.h>

#include <cstddef>
#include <memory>
#include <utility>

namespace audioapi {

ChannelMergerInputNode::ChannelMergerInputNode(
    float sampleRate,
    std::shared_ptr<DSPAudioBuffer> bus,
    size_t channelIndex)
    : AudioNode(sampleRate, ChannelMergerInputOptions()),
      bus_(std::move(bus)),
      channelIndex_(channelIndex) {}

void ChannelMergerInputNode::processNode(const RenderQuantum &quantum) {
  // getInputBuffer() has already summed and downmixed every upstream
  // connection to a single (mono) channel. Copy it into this input's slot in
  // the shared bus.
  bus_->getChannel(channelIndex_)
      ->copy(*getInputBuffer()->getChannel(0), 0, 0, static_cast<size_t>(quantum.frames));
}

} // namespace audioapi
