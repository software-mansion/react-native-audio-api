#pragma once

#include <audioapi/core/AudioParam.h>
#include <audioapi/core/types/ChannelInterpretation.h>
#include <audioapi/core/utils/graph/GraphObject.h>
#include <audioapi/utils/AudioBuffer.hpp>

#include <memory>
#include <vector>

namespace audioapi {
class AudioParam;
}

namespace audioapi::utils::graph {

/// @brief Processable graph node that bridges AudioNode outputs to AudioParam inputs.
///
/// A BridgeNode sits between source AudioNode(s) and the owner AudioNode of a
/// param, forming the path: source(s) → bridge → owner. This lets the graph
/// system detect cycles and compute correct topological ordering for param
/// connections.
///
/// BridgeNodes are:
///   - **Processable** — mixes inputs and writes directly to AudioParam's input buffer.
///   - **Not mixable** — getOutput() returns nullptr, so other nodes won't mix it.
///   - **Always destructible** — removed by compaction when orphaned with no inputs.
///
/// ## Lifetime Management
/// - AudioParamHostObject owns the BridgeNode
/// - BridgeNode co-owns its AudioParam, so the param outlives every render of the bridge
///   whatever the graph's removal order and whichever node the bridge feeds
/// - When AudioParamHostObject is destructed, BridgeNode becomes orphaned
/// - canBeDestructed() always returns true, so it's cleaned up on next compaction
class BridgeNode final : public GraphObject {
 public:
  explicit BridgeNode(std::shared_ptr<AudioParam> param);

  [[nodiscard]] bool canBeDestructed() const override;

  /// @brief Returns nullptr - BridgeNode should not be mixed as input for other nodes.
  [[nodiscard]] const DSPAudioBuffer *getOutput() const override;

  /// @brief Returns the param this bridge represents a connection to.
  [[nodiscard]] AudioParam *param() const;

 protected:
  void processInputs(
      BaseAudioContext &context,
      int framesToProcess,
      const std::vector<const DSPAudioBuffer *> &inputs) override;

 private:
  std::shared_ptr<AudioParam> param_;
};

} // namespace audioapi::utils::graph
