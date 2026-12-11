#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/AudioNode.h>

#include <memory>
#include <vector>

namespace audioapi {

/// @brief The single output of a ChannelMergerNode.
///
/// Its output buffer *is* the shared merger bus: the input nodes fill each
/// channel earlier in the topological order (they connect to this node purely
/// for ordering), so this node neither mixes nor zeroes anything — it only
/// exposes the already-assembled multi-channel bus to downstream nodes.
class ChannelMergerOutputNode : public AudioNode {
 public:
  ChannelMergerOutputNode(float sampleRate, int numberOfChannels);

 protected:
  void processInputs(
      const RenderQuantum &quantum,
      const std::vector<const DSPAudioBuffer *> &inputs) override;
  void processNode(const RenderQuantum &quantum) override;
};

} // namespace audioapi
