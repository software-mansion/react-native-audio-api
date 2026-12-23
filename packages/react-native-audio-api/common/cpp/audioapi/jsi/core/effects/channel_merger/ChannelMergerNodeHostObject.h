#pragma once

#include <audioapi/core/graph/ControlNode.h>
#include <audioapi/jsi/core/AudioNodeHostObject.h>

#include <memory>
#include <vector>

namespace audioapi {
using namespace facebook;

struct ChannelMergerOptions;
class BaseAudioContext;
class ChannelMergerOutputNode;

/// @brief Composite host object for ChannelMergerNode.
///
/// Mirrors the DelayNode composite pattern: the merger is realised as one
/// output (bus) control node — this object's own graph node — plus one control node
/// per input. Incoming connections are routed to the matching input control node;
/// outgoing connections originate from the output node (the default).
class ChannelMergerNodeHostObject : public AudioNodeHostObject {
 public:
  explicit ChannelMergerNodeHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      const ChannelMergerOptions &options);

  [[nodiscard]] size_t getMemoryPressure() const override;

 protected:
  std::shared_ptr<graph::ControlNode> getInput(int inputIndex) override;

 private:
  ChannelMergerOutputNode *outputNode_ = nullptr;
  std::vector<std::shared_ptr<graph::ControlNode>> inputControlNodes_;
};
} // namespace audioapi
