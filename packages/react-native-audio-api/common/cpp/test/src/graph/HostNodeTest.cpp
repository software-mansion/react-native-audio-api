#include <audioapi/core/graph/Graph.h>
#include <gtest/gtest.h>
#include <test/src/graph/TestGraphUtils.h>

#include <memory>

namespace audioapi::test {

// TODO: replace this testcase with more meaningful ones.
TEST(HostNodeTest, TrivialConstruct) {
  auto graph = std::make_shared<graph::Graph>(64);
  graph::MockHostNode node(graph);
  EXPECT_NE(node.rawNode(), nullptr);
}

} // namespace audioapi::test
