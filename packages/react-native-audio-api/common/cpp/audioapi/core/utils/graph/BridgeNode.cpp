#include <audioapi/core/utils/graph/BridgeNode.h>
#include <memory>
#include <utility>
#include <vector>

namespace audioapi::utils::graph {

BridgeNode::BridgeNode(std::shared_ptr<AudioParam> param) : param_(std::move(param)) {}

bool BridgeNode::canBeDestructed() const {
  return true;
}

const DSPAudioBuffer *BridgeNode::getOutput() const {
  return nullptr;
}

AudioParam *BridgeNode::param() const {
  return param_.get();
}

void BridgeNode::processInputs(
    BaseAudioContext & /*context*/,
    int /*framesToProcess*/,
    const std::vector<const DSPAudioBuffer *> &inputs) {
  // Skip processing if param is null (e.g., in tests)
  if (param_ == nullptr) {
    return;
  }

  // Get AudioParam's input buffer and fill it with mixed inputs
  auto inputBuffer = param_->getInputBuffer();
  inputBuffer->zero();
  if (!inputs.empty()) {
    param_->markModulated();
  }

  for (const DSPAudioBuffer *input : inputs) {
    inputBuffer->sum(*input, ChannelInterpretation::SPEAKERS);
  }
}

} // namespace audioapi::utils::graph
