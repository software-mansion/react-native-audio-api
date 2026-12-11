#include <audioapi/core/graph/NodeHandle.h>
#include <memory>
#include <utility>

namespace audioapi::utils::graph {

NodeHandle::NodeHandle(std::unique_ptr<GraphObject> audioNode) : audioNode(std::move(audioNode)) {}

} // namespace audioapi::utils::graph
