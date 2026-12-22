#pragma once

#include <audioapi/core/graph/ControlNode.h>
#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/types/ChannelCountMode.h>
#include <audioapi/core/types/ChannelInterpretation.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/jsi/utils/HostObject.h>

#include <jsi/jsi.h>
#include <cstddef>
#include <memory>

namespace audioapi {
using namespace facebook;

class AudioNode;
class BaseAudioContext;

class AudioNodeHostObject : public HostObject,
                            public graph::ControlNode,
                            public std::enable_shared_from_this<AudioNodeHostObject> {
 public:
  explicit AudioNodeHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      std::unique_ptr<AudioNode> node,
      const AudioNodeOptions &options = AudioNodeOptions());
  ~AudioNodeHostObject() override;

  JSI_PROPERTY_GETTER_DECL(numberOfInputs);
  JSI_PROPERTY_GETTER_DECL(numberOfOutputs);
  JSI_PROPERTY_GETTER_DECL(channelCount);
  JSI_PROPERTY_GETTER_DECL(channelCountMode);
  JSI_PROPERTY_GETTER_DECL(channelInterpretation);

  JSI_PROPERTY_SETTER_DECL(channelCount);
  JSI_PROPERTY_SETTER_DECL(channelCountMode);
  JSI_PROPERTY_SETTER_DECL(channelInterpretation);

  using graph::ControlNode::connect;
  using graph::ControlNode::disconnect;

  JSI_HOST_FUNCTION_DECL(connect);
  JSI_HOST_FUNCTION_DECL(disconnect);

  [[nodiscard]] virtual constexpr size_t getMemoryPressure() const {
    return RENDER_QUANTUM_SIZE * 2 * sizeof(float); // rough estimate of processing buffer size
  }

 protected:
  /// @brief Returns the graph control node that outgoing edges for the given
  /// output index should originate from. The default returns `this` for
  /// output 0 — nodes with a single output need no override. Composite nodes
  /// (ChannelSplitter) route each output to a dedicated internal control
  /// node.
  /// @note JS thread only.
  virtual std::shared_ptr<graph::ControlNode> getOutput(int outputIndex);

  /// @brief Returns the graph control node that incoming edges for the given
  /// input index should terminate at. The default returns `this` for input 0.
  /// Composite nodes (ChannelMerger) route each input to a dedicated
  /// internal control node.
  /// @note JS thread only.
  virtual std::shared_ptr<graph::ControlNode> getInput(int inputIndex);
  /// Updates host + core channelCount and renegotiates when the value changes.
  /// Safe to call from the control (JS) thread only (negotiation reads these fields).
  void updateChannelCount(size_t newChannelCount);

  /// @brief The context this node belongs to, for scheduling audio events on it.
  const std::shared_ptr<BaseAudioContext> context_;

  /// @brief The concrete audio-thread payload backing this host object.
  AudioNode *const audioNode_;

  const int numberOfInputs_;
  const int numberOfOutputs_;
  size_t channelCount_;
  ChannelCountMode channelCountMode_;
  ChannelInterpretation channelInterpretation_;
};
} // namespace audioapi
