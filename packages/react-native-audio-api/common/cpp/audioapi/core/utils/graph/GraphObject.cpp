#include <audioapi/core/utils/graph/GraphObject.h>
#include <cstddef>
#include <vector>

namespace audioapi::utils::graph {

bool GraphObject::canBeDestructed() const {
  return true;
}

bool GraphObject::isProcessable() const {
  return processableState_ != PROCESSABLE_STATE::NOT_PROCESSABLE;
}

void GraphObject::advanceWithoutRender(const RenderQuantum & /*quantum*/) {}

void GraphObject::setProcessableState(PROCESSABLE_STATE state) {
  processableState_ = state;
}

const DSPAudioBuffer *GraphObject::getOutput() const {
  return nullptr;
}

AudioNode *GraphObject::asAudioNode() {
  return nullptr;
}

const AudioNode *GraphObject::asAudioNode() const {
  return nullptr;
}

bool GraphObject::canBreakCycle() const {
  return false;
}

bool GraphObject::isContextOutput() const {
  return false;
}

void GraphObject::processInputs(
    const RenderQuantum & /*quantum*/,
    const std::vector<const DSPAudioBuffer *> & /*inputs*/) {
  // Default: do nothing. Subclasses override for actual processing.
}

void GraphObject::processReader(const RenderQuantum & /*quantum*/) {}

void GraphObject::processWriter(
    const RenderQuantum & /*quantum*/,
    const std::vector<const DSPAudioBuffer *> & /*inputs*/) {}

} // namespace audioapi::utils::graph
