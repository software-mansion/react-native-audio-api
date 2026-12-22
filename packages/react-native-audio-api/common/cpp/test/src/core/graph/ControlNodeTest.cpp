#include <audioapi/core/graph/Graph.h>
#include <gtest/gtest.h>
#include <test/src/core/graph/TestGraphUtils.h>

#include <memory>

namespace audioapi::graph {

// TODO: replace this testcase with more meaningful ones.
TEST(ControlNodeTest, TrivialConstruct) {
  auto graph = std::make_shared<Graph>(64);
  MockControlNode node(graph);
  EXPECT_NE(node.rawNode(), nullptr);
}

} // namespace audioapi::graph
