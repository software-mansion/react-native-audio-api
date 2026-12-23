#pragma once

#include <audioapi/core/graph/ControlNode.h>
#include <audioapi/core/param/ParamControlQueue.h>
#include <audioapi/core/param/ParamQueueBase.hpp>
#include <audioapi/jsi/utils/HostObject.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/Result.hpp>
#include <jsi/jsi.h>
#include <cstddef>
#include <memory>
#include <string>

namespace audioapi {
using namespace facebook;

class AudioParam;
class BaseAudioContext;

/// Rough native footprint of an AudioParamHostObject:
/// two DSPAudioBuffer(RQ) (k-rate + a-rate scratch) + the preallocated control
/// and render event queues (~160 B combined per slot) + atomics.
inline constexpr size_t kAudioParamBytes =
    2 * RENDER_QUANTUM_SIZE * sizeof(float) + AUDIO_PARAM_MAX_QUEUED_EVENTS * 160 + 512;

/// @brief Host object for AudioParam that owns its BridgeNode.
///
/// The BridgeNode is created lazily on the first connectToGraph() call
/// and connected to the owner node (bridge → owner). Sources connecting
/// to this param connect to the bridge node (source → bridge).
///
/// When destroyed, the BridgeNode is removed from the graph.
class AudioParamHostObject : public HostObject {
 public:
  using ControlVertex = graph::ControlGraph::ControlVertex;

  /// @brief Creates an AudioParamHostObject with its BridgeNode.
  /// @param context The context the param belongs to
  /// @param ownerNode The ControlVertex* of the AudioNode that owns this param
  /// @param param The AudioParam this host object represents
  explicit AudioParamHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      ControlVertex *ownerNode,
      const std::shared_ptr<AudioParam> &param);

  ~AudioParamHostObject() override;

  JSI_PROPERTY_GETTER_DECL(value);
  JSI_PROPERTY_GETTER_DECL(defaultValue);
  JSI_PROPERTY_GETTER_DECL(minValue);
  JSI_PROPERTY_GETTER_DECL(maxValue);

  JSI_PROPERTY_SETTER_DECL(value);

  JSI_HOST_FUNCTION_DECL(setValueAtTime);
  JSI_HOST_FUNCTION_DECL(linearRampToValueAtTime);
  JSI_HOST_FUNCTION_DECL(exponentialRampToValueAtTime);
  JSI_HOST_FUNCTION_DECL(setTargetAtTime);
  JSI_HOST_FUNCTION_DECL(setValueCurveAtTime);
  JSI_HOST_FUNCTION_DECL(cancelScheduledValues);
  JSI_HOST_FUNCTION_DECL(cancelAndHoldAtTime);
  JSI_HOST_FUNCTION_DECL(checkCurveExclusion);

  /// @brief Returns the bridge node for this param (for source → bridge connections).
  [[nodiscard]] ControlVertex *bridgeNode() const {
    return bridgeNode_;
  }

  void connectToGraph();

 private:
  friend class AudioNodeHostObject;

  std::shared_ptr<graph::Graph> graph_;
  std::shared_ptr<BaseAudioContext> context_;
  /// The owner's vertex belongs to the owner's HostObject, which JS may release before this one,
  /// so it is referred to by its handle and looked up when needed.
  std::weak_ptr<graph::NodeHandle> owner_;
  ControlVertex *bridgeNode_ = nullptr;
  bool isConnectedToGraph_ = false;
  std::shared_ptr<AudioParam> param_;
  ParamControlQueue controlQueue_;
  float defaultValue_;
  float minValue_;
  float maxValue_;

  Result<NoneType, std::string> checkCurveExclusionFromJSI(
      jsi::Runtime &runtime,
      const jsi::Value *args);
};
} // namespace audioapi
