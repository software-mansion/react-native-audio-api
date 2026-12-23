#include <audioapi/core/graph/NodeHandle.h>
#include <memory>
#include <utility>

namespace audioapi::graph {

NodeHandle::NodeHandle(std::unique_ptr<GraphObject> audioNode) : audioNode(std::move(audioNode)) {}

} // namespace audioapi::graph
