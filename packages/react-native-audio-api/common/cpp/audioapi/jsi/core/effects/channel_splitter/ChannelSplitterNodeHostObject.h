#pragma once

#include <audioapi/core/graph/ControlNode.h>
#include <audioapi/jsi/core/AudioNodeHostObject.h>

#include <memory>
#include <vector>

namespace audioapi {
using namespace facebook;

struct ChannelSplitterOptions;
class BaseAudioContext;
class ChannelSplitterInputNode;

/// @brief Composite host object for ChannelSplitterNode.
///
/// The splitter is realised as one input (bus) control node — this object's own
/// graph node — plus one mono control node per output. Incoming connections
/// terminate at the input node (the default); outgoing connections originate
/// from the matching output control node.
class ChannelSplitterNodeHostObject : public AudioNodeHostObject {
 public:
  explicit ChannelSplitterNodeHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      const ChannelSplitterOptions &options);

  [[nodiscard]] size_t getMemoryPressure() const override;

 protected:
  std::shared_ptr<graph::ControlNode> getOutput(int outputIndex) override;

 private:
  ChannelSplitterInputNode *inputNode_ = nullptr;
  std::vector<std::shared_ptr<graph::ControlNode>> outputControlNodes_;
};
} // namespace audioapi
