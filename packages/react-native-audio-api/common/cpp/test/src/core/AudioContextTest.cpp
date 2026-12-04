#include <audioapi/core/AudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/effects/BiquadFilterNode.h>
#include <audioapi/core/effects/DelayNode.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/effects/StereoPannerNode.h>
#include <audioapi/core/sources/ConstantSourceNode.h>
#include <audioapi/core/sources/OscillatorNode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/graph/HostNode.h>
#include <audioapi/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <test/src/MockAudioEventHandlerRegistry.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <new>
#include <numeric>
#include <optional>
#include <random>
#include <thread>
#include <vector>

using namespace audioapi;

// NOLINTBEGIN

namespace {

class FakeAudioPlayer : public AudioPlayer {
 public:
  using AudioPlayer::AudioPlayer;

  bool start() override {
    renderGate_->arm();
    return true;
  }
  void stop() override {
    renderGate_->disarm();
    ++stopCount;
  }
  bool resume() override {
    return start();
  }
  void suspend() override {
    stop();
  }
  void cleanup() override {}
  [[nodiscard]] double getBaseLatency() const override {
    return 0.0;
  }
  [[nodiscard]] double getOutputLatency() const override {
    return 0.0;
  }
  [[nodiscard]] bool isRunning() const override {
    return renderGate_->isArmed();
  }
  std::optional<OutputPresentation> getOutputPresentation() override {
    return std::nullopt;
  }

  [[nodiscard]] std::shared_ptr<AudioContext> boundContext() const {
    return context_.lock();
  }

  /// One quantum the way a platform stream callback renders it: through the render gate.
  void renderQuantum() {
    renderBuffer_ = std::make_unique<DSPAudioBuffer>(RENDER_QUANTUM_SIZE, 2, sampleRate_);
    const auto pass = renderGate_->enter();
    if (pass.isAdmitted()) {
      renderNormalizedQuantum(RENDER_QUANTUM_SIZE);
    }
  }

  int stopCount = 0;
};

bool failPlayerCreation = false;
std::shared_ptr<FakeAudioPlayer> lastPlayer;

/// Exposes the driver mutex so a test can start the context the way its lifecycle lane does.
class TestAudioContext : public AudioContext {
 public:
  TestAudioContext()
      : AudioContext(
            44100,
            AndroidOutputProfile::Media,
            std::make_shared<MockAudioEventHandlerRegistry>(),
            AudioContextLatencyHint::INTERACTIVE) {}

  bool startDriver() {
    std::scoped_lock lock(driverMutex_);
    return start();
  }
};

/// Pauses its first render until `release` is set, then reads the context it was handed, so a test
/// can drop the context's last owner while a render that still uses the context is in flight.
class PausingNode : public AudioNode {
 public:
  PausingNode(
      const std::shared_ptr<BaseAudioContext> &context,
      std::promise<void> &entered,
      std::shared_future<void> release,
      double &timeReadAfterRelease)
      : AudioNode(context->getSampleRate()),
        entered_(entered),
        release_(std::move(release)),
        timeReadAfterRelease_(timeReadAfterRelease) {}

 protected:
  void processNode(BaseAudioContext &context, int framesToProcess) override {
    if (paused_) {
      return;
    }
    paused_ = true;
    entered_.set_value();
    release_.wait();
    timeReadAfterRelease_ = context.getCurrentTime();
  }

 private:
  std::promise<void> &entered_;
  std::shared_future<void> release_;
  double &timeReadAfterRelease_;
  bool paused_ = false;
};

} // namespace

std::shared_ptr<AudioPlayer> audioapi::createPlatformAudioPlayer(
    const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
    float sampleRate,
    std::mutex *driverMutex,
    AudioContextLatencyHint latencyHint,
    AndroidOutputProfile) {
  if (failPlayerCreation) {
    throw std::bad_alloc();
  }
  lastPlayer = std::make_shared<FakeAudioPlayer>(renderAudio, sampleRate, driverMutex, latencyHint);
  return lastPlayer;
}

class AudioContextTest : public ::testing::Test {
 protected:
  void TearDown() override {
    failPlayerCreation = false;
    lastPlayer.reset();
  }
};

// RNAA-608: a failed player creation must throw from construction, not crash in the destructor of
// a context that never got a player.
TEST_F(AudioContextTest, PlayerCreationFailureThrowsFromConstruction) {
  failPlayerCreation = true;
  EXPECT_THROW(std::make_shared<TestAudioContext>(), std::bad_alloc);
}

TEST_F(AudioContextTest, DestroyingAnUnclosedContextStopsThePlayer) {
  std::make_shared<TestAudioContext>().reset();
  EXPECT_EQ(lastPlayer->stopCount, 1);
}

TEST_F(AudioContextTest, StartingBindsThePlayerToTheContext) {
  auto context = std::make_shared<TestAudioContext>();
  EXPECT_EQ(lastPlayer->boundContext(), nullptr);

  EXPECT_TRUE(context->startDriver());

  EXPECT_EQ(lastPlayer->boundContext(), context);
}

// Render code is handed its context and never owns it. That is safe because the last owner,
// wherever it drops the context, waits in the destructor for the render in flight to return.
// Under --ubasan a destructor that did not wait shows as a use-after-free.
TEST_F(AudioContextTest, DroppingTheLastOwnerWaitsForTheRenderUsingTheContext) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->startDriver());
  std::promise<void> entered;
  std::promise<void> release;
  double timeReadAfterRelease = -1.0;
  {
    auto graph = context->getGraph();
    auto *destination =
        graph->addNode(std::make_unique<AudioDestinationNode>(context->getSampleRate()));
    auto *pausing = graph->addNode(
        std::make_unique<PausingNode>(
            context, entered, release.get_future().share(), timeReadAfterRelease));
    ASSERT_TRUE(graph->addEdge(pausing, destination).is_ok());
  }

  auto player = lastPlayer;
  std::thread render([player] { player->renderQuantum(); });
  entered.get_future().wait();

  std::thread dropLastOwner([owner = std::move(context)]() mutable { owner.reset(); });
  // Gives the destructor time to start waiting; the test holds either way.
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  release.set_value();

  render.join();
  dropLastOwner.join();
  EXPECT_EQ(timeReadAfterRelease, 0.0);
}

// The JS thread releases a context and its node HostObjects in any order while the audio thread
// keeps rendering, so every order must be safe with a render in flight. Run under --ubasan (a
// render outliving what it reads is a use-after-free) and --tsan (it is a race).
TEST_F(AudioContextTest, AnyTeardownOrderIsSafeWhileTheAudioThreadRenders) {
  constexpr unsigned kSeeds = 100;
  for (unsigned seed = 0; seed < kSeeds; ++seed) {
    std::mt19937 random(seed);
    auto context = std::make_shared<TestAudioContext>();
    ASSERT_TRUE(context->startDriver());
    auto player = lastPlayer;

    std::vector<std::unique_ptr<utils::graph::HostNode>> nodes;
    auto add = [&](std::unique_ptr<AudioNode> node) {
      nodes.push_back(
          std::make_unique<utils::graph::HostNode>(context->getGraph(), std::move(node)));
    };
    add(std::make_unique<AudioDestinationNode>(context->getSampleRate()));
    add(std::make_unique<GainNode>(context->getSampleRate(), GainOptions()));
    add(std::make_unique<DelayNode>(context->getSampleRate(), DelayOptions()));
    add(std::make_unique<BiquadFilterNode>(context->getSampleRate(), BiquadFilterOptions()));
    add(std::make_unique<StereoPannerNode>(context->getSampleRate(), StereoPannerOptions()));
    // Sources come last: they have no inputs, so nothing may connect to a node from here on.
    const size_t firstSource = nodes.size();
    auto oscillator = std::make_unique<OscillatorNode>(context, OscillatorOptions());
    oscillator->start(0.0);
    add(std::move(oscillator));
    auto constant = std::make_unique<ConstantSourceNode>(context, ConstantSourceOptions());
    constant->start(0.0);
    add(std::move(constant));

    std::atomic<bool> rendering{true};
    std::thread audioThread([&rendering, player] {
      while (rendering.load(std::memory_order_relaxed)) {
        player->renderQuantum();
      }
    });

    // Each node feeds a random earlier one that has inputs, which keeps the graph acyclic and ends
    // at the destination (index 0).
    for (size_t node = 1; node < nodes.size(); ++node) {
      std::uniform_int_distribution<size_t> earlier(0, std::min(node, firstSource) - 1);
      (void)nodes[node]->connect(*nodes[earlier(random)]);
    }

    // Index nodes.size() stands for the context HostObject's reference; whichever release comes
    // last destroys the context.
    std::vector<size_t> releaseOrder(nodes.size() + 1);
    std::iota(releaseOrder.begin(), releaseOrder.end(), 0);
    std::shuffle(releaseOrder.begin(), releaseOrder.end(), random);
    for (size_t released : releaseOrder) {
      std::this_thread::yield();
      if (released == nodes.size()) {
        context.reset();
      } else {
        nodes[released].reset();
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

    rendering.store(false, std::memory_order_relaxed);
    audioThread.join();
  }
}

// NOLINTEND
