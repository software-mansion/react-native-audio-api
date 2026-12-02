#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/utils/graph/HostNode.h>
#include <audioapi/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <test/src/MockAudioEventHandlerRegistry.h>
#include <memory>

using namespace audioapi;

// NOLINTBEGIN

namespace {

constexpr int SAMPLE_RATE = 44100;

std::shared_ptr<OfflineAudioContext> makeContext() {
  return std::make_shared<OfflineAudioContext>(
      1, SAMPLE_RATE, SAMPLE_RATE, std::make_shared<MockAudioEventHandlerRegistry>());
}

} // namespace

// Node HostObjects keep the graph alive (`HostNode` holds it), so a graph and its nodes can
// outlive their context; graph events after that must not reach anything the context owned.
TEST(ContextLifetimeTest, NodesThatOutliveTheirContextCanStillBeConnected) {
  auto context = makeContext();
  utils::graph::HostNode source(
      context->getGraph(), std::make_unique<GainNode>(context, GainOptions()));
  utils::graph::HostNode destination(
      context->getGraph(), std::make_unique<AudioDestinationNode>(context));

  context.reset();

  EXPECT_TRUE(source.connect(destination).is_ok());
  EXPECT_TRUE(source.disconnect(destination).is_ok());
}

// NOLINTEND
