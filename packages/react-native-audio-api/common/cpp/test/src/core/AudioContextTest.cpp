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
#include <cstdint>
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
    beginOutputGeneration();
    wasArmedAtStart = renderGate_->isArmed();
    isStreaming_ = startSucceeds;
    ++startCount;
    return startSucceeds;
  }
  void stop() override {
    wasArmedAtStop = renderGate_->isArmed();
    isStreaming_ = false;
    ++stopCount;
  }
  void cleanup() override {
    ++cleanupCount;
  }
  [[nodiscard]] double getBaseLatency() const override {
    return 0.0;
  }
  [[nodiscard]] double getOutputLatency() const override {
    return 0.0;
  }
  [[nodiscard]] bool isRunning() const override {
    return isStreaming_ && renderGate_->isArmed();
  }
  std::optional<OutputPresentation> getOutputPresentation() override {
    return std::nullopt;
  }

  /// The stream dies or is interrupted, and nothing has been reported yet.
  void loseStream() {
    isStreaming_ = false;
  }

  [[nodiscard]] std::shared_ptr<StreamFailureReporter> streamFailures() const {
    return streamFailures_;
  }

  /// One device buffer the way a platform stream callback renders it: through the render gate.
  /// Returns its first channel, empty when the gate admitted no render.
  std::vector<float> render(int numFrames) {
    const auto pass = renderGate_->enter();
    if (!pass.isAdmitted()) {
      return {};
    }

    std::vector<float> output(numFrames);
    renderOutput(
        numFrames,
        OutputTime{},
        [&output](const DSPAudioBuffer &source, int sourceStart, int outputStart, int frames) {
          source[0].copyTo(output.data(), sourceStart, outputStart, frames);
        });
    return output;
  }

  /// Context frame of the first sample of the last rendered device buffer.
  [[nodiscard]] std::int64_t lastOutputFrame() {
    const auto anchor = latestOutputAnchor();
    return anchor ? anchor->contextFrame : -1;
  }

  bool startSucceeds = true;
  bool wasArmedAtStart = false;
  bool wasArmedAtStop = true;
  int startCount = 0;
  int stopCount = 0;
  int cleanupCount = 0;

 private:
  std::atomic<bool> isStreaming_{false};
};

bool failPlayerCreation = false;
std::shared_ptr<FakeAudioPlayer> lastPlayer;

/// Runs the lifecycle calls the way the HostObject does, without its JS promise.
class TestAudioContext : public AudioContext {
 public:
  explicit TestAudioContext(
      const std::shared_ptr<MockAudioEventHandlerRegistry> &registry =
          std::make_shared<MockAudioEventHandlerRegistry>())
      : AudioContext(
            44100,
            AndroidOutputProfile::Media,
            registry,
            AudioContextLatencyHint::INTERACTIVE) {}

  bool lockedResume() {
    bool succeeded = false;
    runLifecycleOperation([&] { succeeded = resume().is_ok(); });
    return succeeded;
  }
  bool lockedSuspend() {
    bool succeeded = false;
    runLifecycleOperation([&] { succeeded = suspend().is_ok(); });
    return succeeded;
  }
  bool lockedClose() {
    bool succeeded = false;
    runLifecycleOperation([&] { succeeded = close().is_ok(); });
    return succeeded;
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
  void processNode(const RenderQuantum &quantum) override {
    if (paused_) {
      return;
    }
    paused_ = true;
    entered_.set_value();
    release_.wait();
    timeReadAfterRelease_ = quantum.startTime;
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
    const std::shared_ptr<AudioThreadGate> &renderGate,
    const std::shared_ptr<StreamFailureReporter> &streamFailures,
    AudioContextLatencyHint latencyHint,
    AndroidOutputProfile) {
  if (failPlayerCreation) {
    throw std::bad_alloc();
  }
  lastPlayer = std::make_shared<FakeAudioPlayer>(
      renderAudio, sampleRate, renderGate, streamFailures, latencyHint);
  return lastPlayer;
}

class AudioContextTest : public ::testing::Test {
 protected:
  /// Whether an event scheduled now runs on the calling thread instead of waiting for a render.
  static bool runsEventsInline(TestAudioContext &context) {
    auto hasRun = std::make_shared<bool>(false);
    EXPECT_TRUE(context.scheduleAudioEvent([hasRun](BaseAudioContext &) { *hasRun = true; }));
    return *hasRun;
  }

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

TEST_F(AudioContextTest, GateIsArmedBeforeTheStreamStartsAndDisarmedBeforeItStops) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());
  auto player = lastPlayer;
  EXPECT_TRUE(player->wasArmedAtStart);
  EXPECT_FALSE(player->render(RENDER_QUANTUM_SIZE).empty());

  context.reset();

  EXPECT_FALSE(player->wasArmedAtStop);
  EXPECT_TRUE(player->render(RENDER_QUANTUM_SIZE).empty());
}

TEST_F(AudioContextTest, FailedStartLeavesTheGateDisarmed) {
  auto context = std::make_shared<TestAudioContext>();
  lastPlayer->startSucceeds = false;

  EXPECT_FALSE(context->lockedResume());

  EXPECT_FALSE(context->isRendering());
  EXPECT_TRUE(lastPlayer->render(RENDER_QUANTUM_SIZE).empty());
}

TEST_F(AudioContextTest, EventsRunInlineExceptWhileRendering) {
  auto context = std::make_shared<TestAudioContext>();
  EXPECT_TRUE(runsEventsInline(*context));

  ASSERT_TRUE(context->lockedResume());
  EXPECT_FALSE(runsEventsInline(*context));

  ASSERT_TRUE(context->lockedSuspend());
  EXPECT_TRUE(runsEventsInline(*context));

  ASSERT_TRUE(context->lockedClose());
  EXPECT_TRUE(runsEventsInline(*context));
}

TEST_F(AudioContextTest, ResumeWhileRunningDoesNotRestartTheStream) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());

  EXPECT_TRUE(context->lockedResume());

  EXPECT_EQ(lastPlayer->startCount, 1);
  EXPECT_TRUE(context->isRendering());
}

TEST_F(AudioContextTest, SuspendStopsRenderingUntilTheNextResume) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());

  EXPECT_TRUE(context->lockedSuspend());
  EXPECT_FALSE(context->isRendering());
  EXPECT_EQ(lastPlayer->stopCount, 1);
  EXPECT_TRUE(lastPlayer->render(RENDER_QUANTUM_SIZE).empty());

  EXPECT_TRUE(context->lockedResume());
  EXPECT_TRUE(context->isRendering());
  EXPECT_FALSE(lastPlayer->render(RENDER_QUANTUM_SIZE).empty());
}

TEST_F(AudioContextTest, SuspendWhileSuspendedDoesNothing) {
  auto context = std::make_shared<TestAudioContext>();

  EXPECT_TRUE(context->lockedSuspend());

  EXPECT_FALSE(context->isRendering());
  EXPECT_EQ(lastPlayer->stopCount, 0);
}

// Headphones unplugged, then a suspend before the failure is reported: a gate left armed would make
// the recovery play on the new device.
TEST_F(AudioContextTest, SuspendWhileTheStreamIsLostStopsRendering) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());
  lastPlayer->loseStream();

  EXPECT_TRUE(context->lockedSuspend());

  EXPECT_FALSE(context->isRendering());
  EXPECT_EQ(lastPlayer->stopCount, 1);
  EXPECT_TRUE(lastPlayer->render(RENDER_QUANTUM_SIZE).empty());
}

TEST_F(AudioContextTest, ResumeRestartsALostStream) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());
  lastPlayer->loseStream();

  EXPECT_TRUE(context->lockedResume());

  EXPECT_EQ(lastPlayer->startCount, 2);
  EXPECT_TRUE(lastPlayer->isRunning());
  EXPECT_TRUE(context->isRendering());
}

// A lost stream can come back by itself while a resume restarts it, so the resume must leave the
// graph's queues to the audio thread. Run under --tsan: a second consumer is a race.
TEST_F(AudioContextTest, ResumeOfALostStreamIsSafeWhileTheAudioThreadRenders) {
  constexpr int kRestarts = 200;
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());

  std::atomic<bool> rendering{true};
  std::thread audioThread([&rendering, player = lastPlayer] {
    while (rendering.load(std::memory_order_relaxed)) {
      player->render(RENDER_QUANTUM_SIZE);
    }
  });

  for (int i = 0; i < kRestarts; ++i) {
    // Gives the graph's queues something to consume.
    utils::graph::HostNode gain(
        context->getGraph(), std::make_unique<GainNode>(context->getSampleRate(), GainOptions()));
    lastPlayer->loseStream();
    EXPECT_TRUE(context->lockedResume());
  }

  rendering.store(false, std::memory_order_relaxed);
  audioThread.join();
  EXPECT_EQ(lastPlayer->startCount, kRestarts + 1);
}

TEST_F(AudioContextTest, CloseStopsThePlayerFromEveryState) {
  enum class From { Suspended, Running, StreamLost };
  for (const auto from : {From::Suspended, From::Running, From::StreamLost}) {
    SCOPED_TRACE(static_cast<int>(from));
    auto context = std::make_shared<TestAudioContext>();
    if (from != From::Suspended) {
      ASSERT_TRUE(context->lockedResume());
    }
    if (from == From::StreamLost) {
      lastPlayer->loseStream();
    }

    EXPECT_TRUE(context->lockedClose());

    EXPECT_TRUE(context->isClosed());
    EXPECT_FALSE(context->isRendering());
    EXPECT_EQ(lastPlayer->stopCount, 1);
    EXPECT_EQ(lastPlayer->cleanupCount, 1);
    EXPECT_TRUE(lastPlayer->render(RENDER_QUANTUM_SIZE).empty());

    // The destructor leaves a closed player alone.
    context.reset();
    EXPECT_EQ(lastPlayer->stopCount, 1);
    EXPECT_EQ(lastPlayer->cleanupCount, 1);
  }
}

TEST_F(AudioContextTest, ClosedContextRejectsEveryTransition) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedClose());

  EXPECT_FALSE(context->lockedResume());
  EXPECT_FALSE(context->lockedSuspend());
  EXPECT_FALSE(context->lockedClose());

  EXPECT_TRUE(context->isClosed());
  EXPECT_EQ(lastPlayer->startCount, 0);
  EXPECT_EQ(lastPlayer->stopCount, 1);
}

TEST_F(AudioContextTest, StreamFailureAfterCloseDoesNothing) {
  auto registry = std::make_shared<MockAudioEventHandlerRegistry>();
  auto context = std::make_shared<TestAudioContext>(registry);
  context->assignOnErrorCallbackId(1);
  context->assignOnStateChangeCallbackId(2);
  ASSERT_TRUE(context->lockedResume());
  ASSERT_TRUE(context->lockedClose());
  EXPECT_CALL(*registry, dispatchEvent).Times(0);

  lastPlayer->streamFailures()->report([] { return true; });

  EXPECT_TRUE(context->isClosed());
  EXPECT_EQ(lastPlayer->stopCount, 1);
}

TEST_F(AudioContextTest, FailedRestartOfALostStreamSuspends) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());
  lastPlayer->loseStream();
  lastPlayer->startSucceeds = false;

  EXPECT_FALSE(context->lockedResume());

  EXPECT_EQ(context->getState(), ContextState::SUSPENDED);
}

TEST_F(AudioContextTest, StateChangeFiresAfterThePromiseIsSettled) {
  auto registry = std::make_shared<MockAudioEventHandlerRegistry>();
  auto context = std::make_shared<TestAudioContext>(registry);
  context->assignOnStateChangeCallbackId(1);
  ASSERT_TRUE(context->lockedResume());
  lastPlayer->loseStream();
  lastPlayer->startSucceeds = false;

  bool promiseSettled = false;
  EXPECT_CALL(*registry, dispatchEvent(AudioEvent::STATE_CHANGE, 1, ::testing::_))
      .WillOnce([&](AudioEvent, uint64_t, AudioEventPayload &&) {
        EXPECT_TRUE(promiseSettled);
        return true;
      });
  context->runLifecycleOperation([&] {
    EXPECT_TRUE(context->resume().is_err());
    promiseSettled = true;
  });
}

TEST_F(AudioContextTest, StreamFailureStopsTheContextAndAllowsARestart) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());

  lastPlayer->streamFailures()->report([] { return true; });

  EXPECT_EQ(lastPlayer->stopCount, 1);
  EXPECT_EQ(context->getState(), ContextState::SUSPENDED);
  EXPECT_TRUE(context->lockedResume());
  EXPECT_TRUE(context->isRendering());
  EXPECT_TRUE(lastPlayer->isRunning());
}

TEST_F(AudioContextTest, StreamFailureFiresErrorThenStateChange) {
  auto registry = std::make_shared<MockAudioEventHandlerRegistry>();
  auto context = std::make_shared<TestAudioContext>(registry);
  context->assignOnErrorCallbackId(1);
  context->assignOnStateChangeCallbackId(2);
  ASSERT_TRUE(context->lockedResume());

  ::testing::InSequence inOrder;
  EXPECT_CALL(*registry, dispatchEvent(AudioEvent::CONTEXT_ERROR, 1, ::testing::_));
  EXPECT_CALL(*registry, dispatchEvent(AudioEvent::STATE_CHANGE, 2, ::testing::_));
  lastPlayer->streamFailures()->report([] { return true; });
}

TEST_F(AudioContextTest, StreamFailureWhileSuspendedFiresOnlyError) {
  auto registry = std::make_shared<MockAudioEventHandlerRegistry>();
  auto context = std::make_shared<TestAudioContext>(registry);
  context->assignOnErrorCallbackId(1);
  context->assignOnStateChangeCallbackId(2);
  ASSERT_TRUE(context->lockedResume());
  ASSERT_TRUE(context->lockedSuspend());

  EXPECT_CALL(*registry, dispatchEvent(AudioEvent::CONTEXT_ERROR, 1, ::testing::_));
  EXPECT_CALL(*registry, dispatchEvent(AudioEvent::STATE_CHANGE, 2, ::testing::_)).Times(0);
  lastPlayer->streamFailures()->report([] { return true; });

  EXPECT_EQ(context->getState(), ContextState::SUSPENDED);
  EXPECT_EQ(lastPlayer->stopCount, 1);
}

TEST_F(AudioContextTest, RecoveredStreamKeepsTheContextRunning) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());

  lastPlayer->streamFailures()->report([] { return false; });

  EXPECT_EQ(lastPlayer->stopCount, 0);
  EXPECT_TRUE(lastPlayer->isRunning());
}

// The stream can come back on another thread at any moment, so the caller must not consume the
// queue.
TEST_F(AudioContextTest, EventsWaitForTheAudioThreadWhileTheStreamIsLost) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());
  lastPlayer->loseStream();
  bool hasRun = false;

  EXPECT_TRUE(context->scheduleAudioEvent([&hasRun](BaseAudioContext &) { hasRun = true; }));
  EXPECT_FALSE(hasRun);

  lastPlayer->render(RENDER_QUANTUM_SIZE);
  EXPECT_TRUE(hasRun);
}

TEST_F(AudioContextTest, StreamFailureAfterTheContextIsGoneDoesNothing) {
  std::make_shared<TestAudioContext>().reset();
  bool asked = false;

  lastPlayer->streamFailures()->report([&asked] {
    asked = true;
    return true;
  });

  EXPECT_FALSE(asked);
}

TEST_F(AudioContextTest, DroppingTheLastOwnerWaitsForAFailureReport) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());
  std::promise<void> entered;
  std::promise<void> release;
  std::atomic<bool> destroyed{false};
  bool destroyedDuringReport = true;

  std::thread errorThread([&, failures = lastPlayer->streamFailures()] {
    failures->report([&] {
      entered.set_value();
      release.get_future().wait();
      destroyedDuringReport = destroyed.load();
      return true;
    });
  });
  entered.get_future().wait();

  std::thread dropLastOwner([&destroyed, owner = std::move(context)]() mutable {
    owner.reset();
    destroyed.store(true);
  });
  // Gives the destructor time to start waiting; the test holds either way.
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  release.set_value();

  errorThread.join();
  dropLastOwner.join();
  EXPECT_FALSE(destroyedDuringReport);
}

// Device buffers that are not whole quanta must still play every rendered frame once, in order.
TEST(AudioPlayerTest, CarriesTheRestOfAQuantumOverToTheNextDeviceBuffer) {
  auto gate = std::make_shared<AudioThreadGate>();
  // Peaks at 1, which the player's normalization leaves untouched.
  const auto sampleAt = [](int frame) {
    return static_cast<float>(frame % RENDER_QUANTUM_SIZE + 1) / RENDER_QUANTUM_SIZE;
  };
  FakeAudioPlayer player(
      [&sampleAt](DSPAudioBuffer *buffer, int numFrames) {
        EXPECT_EQ(numFrames, RENDER_QUANTUM_SIZE);
        for (int frame = 0; frame < numFrames; ++frame) {
          (*buffer)[0][frame] = sampleAt(frame);
        }
      },
      44100,
      gate,
      std::make_shared<StreamFailureReporter>(nullptr),
      AudioContextLatencyHint::INTERACTIVE);
  gate->arm();
  player.start();

  int played = 0;
  for (const int bufferSize : {300, 50, 10, 300}) {
    const auto output = player.render(bufferSize);
    EXPECT_EQ(player.lastOutputFrame(), played);
    for (const float sample : output) {
      ASSERT_EQ(sample, sampleAt(played));
      ++played;
    }
  }

  // 660 frames played out of 6 quanta; a restart goes on with the 108 left over.
  gate->disarm();
  player.stop();
  gate->arm();
  player.start();
  EXPECT_EQ(player.render(1).front(), sampleAt(played));
  EXPECT_EQ(player.lastOutputFrame(), played);
}

// Render code is handed its context and never owns it. That is safe because the last owner,
// wherever it drops the context, waits in the destructor for the render in flight to return.
// Under --ubasan a destructor that did not wait shows as a use-after-free.
TEST_F(AudioContextTest, DroppingTheLastOwnerWaitsForTheRenderUsingTheContext) {
  auto context = std::make_shared<TestAudioContext>();
  ASSERT_TRUE(context->lockedResume());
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
  std::thread render([player] { player->render(RENDER_QUANTUM_SIZE); });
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
    ASSERT_TRUE(context->lockedResume());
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
        player->render(RENDER_QUANTUM_SIZE);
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
