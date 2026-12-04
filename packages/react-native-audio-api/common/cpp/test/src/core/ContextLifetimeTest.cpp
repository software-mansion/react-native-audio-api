#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/effects/BiquadFilterNode.h>
#include <audioapi/core/effects/DelayNode.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/effects/StereoPannerNode.h>
#include <audioapi/core/sources/ConstantSourceNode.h>
#include <audioapi/core/sources/OscillatorNode.h>
#include <audioapi/core/utils/graph/HostNode.h>
#include <audioapi/types/NodeOptions.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <gtest/gtest.h>
#include <test/src/MockAudioEventHandlerRegistry.h>
#include <algorithm>
#include <memory>
#include <numeric>
#include <random>
#include <vector>

using namespace audioapi;

// NOLINTBEGIN

namespace {

constexpr int SAMPLE_RATE = 44100;

std::shared_ptr<OfflineAudioContext> makeContext() {
  return std::make_shared<OfflineAudioContext>(
      1, SAMPLE_RATE, SAMPLE_RATE, std::make_shared<MockAudioEventHandlerRegistry>());
}

void renderQuantum(BaseAudioContext &context) {
  DSPAudioBuffer out(RENDER_QUANTUM_SIZE, 1, static_cast<float>(SAMPLE_RATE));
  context.processGraph(&out, RENDER_QUANTUM_SIZE);
}

constexpr size_t SOURCE_COUNT = 2;

/// One node HostObject of each kind a test graph mixes: the destination, effects with params,
/// tail-bearing nodes, and started sources. The sources are the last `SOURCE_COUNT` nodes; they
/// have no inputs, so nothing may connect to them.
std::vector<std::unique_ptr<utils::graph::HostNode>> makeNodes(
    const std::shared_ptr<OfflineAudioContext> &context) {
  std::vector<std::unique_ptr<utils::graph::HostNode>> nodes;
  auto add = [&](std::unique_ptr<AudioNode> node) {
    nodes.push_back(std::make_unique<utils::graph::HostNode>(context->getGraph(), std::move(node)));
  };
  add(std::make_unique<AudioDestinationNode>(context->getSampleRate()));
  add(std::make_unique<GainNode>(context->getSampleRate(), GainOptions()));
  add(std::make_unique<DelayNode>(context->getSampleRate(), DelayOptions()));
  add(std::make_unique<BiquadFilterNode>(context->getSampleRate(), BiquadFilterOptions()));
  add(std::make_unique<StereoPannerNode>(context->getSampleRate(), StereoPannerOptions()));
  auto oscillator = std::make_unique<OscillatorNode>(context, OscillatorOptions());
  oscillator->start(0.0);
  add(std::move(oscillator));
  auto constant = std::make_unique<ConstantSourceNode>(context, ConstantSourceOptions());
  constant->start(0.0);
  add(std::move(constant));
  return nodes;
}

} // namespace

// A node HostObject holds the pointer `BaseAudioContext::getGraph()` hands out, which owns the
// context, so the context stays usable for as long as JS can reach one of its nodes.
TEST(ContextLifetimeTest, ContextLivesUntilItsLastNodeIsReleased) {
  auto context = makeContext();
  std::weak_ptr<BaseAudioContext> observedContext = context;
  auto source = std::make_unique<utils::graph::HostNode>(
      context->getGraph(), std::make_unique<GainNode>(context->getSampleRate(), GainOptions()));
  auto destination = std::make_unique<utils::graph::HostNode>(
      context->getGraph(), std::make_unique<AudioDestinationNode>(context->getSampleRate()));

  context.reset();

  ASSERT_FALSE(observedContext.expired());
  EXPECT_TRUE(source->connect(*destination).is_ok());
  renderQuantum(*observedContext.lock());

  source.reset();
  EXPECT_FALSE(observedContext.expired());
  destination.reset();
  EXPECT_TRUE(observedContext.expired());
}

// A JS runtime finalizes a context HostObject and its node HostObjects in no particular order, so
// every order must be safe, and whichever is released last must destroy the context. Run under
// --ubasan, where an unsafe order shows as a use-after-free.
TEST(ContextLifetimeTest, AnyTeardownOrderOfContextAndNodesIsSafe) {
  constexpr unsigned kSeeds = 200;
  for (unsigned seed = 0; seed < kSeeds; ++seed) {
    std::mt19937 random(seed);
    auto context = makeContext();
    std::weak_ptr<OfflineAudioContext> observedContext = context;
    auto nodes = makeNodes(context);
    const size_t firstSource = nodes.size() - SOURCE_COUNT;

    // Each node feeds a random earlier one that has inputs, which keeps the graph acyclic and ends
    // at the destination (index 0).
    for (size_t node = 1; node < nodes.size(); ++node) {
      std::uniform_int_distribution<size_t> earlier(0, std::min(node, firstSource) - 1);
      (void)nodes[node]->connect(*nodes[earlier(random)]);
    }
    for (int quantum = 0; quantum < 3; ++quantum) {
      renderQuantum(*context);
    }

    // Index nodes.size() stands for the context HostObject's reference.
    std::vector<size_t> releaseOrder(nodes.size() + 1);
    std::iota(releaseOrder.begin(), releaseOrder.end(), 0);
    std::shuffle(releaseOrder.begin(), releaseOrder.end(), random);
    for (size_t released : releaseOrder) {
      if (released == nodes.size()) {
        context.reset();
      } else {
        nodes[released].reset();
      }

      if (auto livingContext = observedContext.lock()) {
        renderQuantum(*livingContext);
      }
      std::vector<size_t> survivors;
      for (size_t node = 0; node < nodes.size(); ++node) {
        if (nodes[node] != nullptr) {
          survivors.push_back(node);
        }
      }
      if (survivors.size() >= 2 && survivors[0] < firstSource) {
        (void)nodes[survivors[1]]->connect(*nodes[survivors[0]]);
        (void)nodes[survivors[1]]->disconnect(*nodes[survivors[0]]);
      }
    }
    EXPECT_TRUE(observedContext.expired());
  }
}

// NOLINTEND
