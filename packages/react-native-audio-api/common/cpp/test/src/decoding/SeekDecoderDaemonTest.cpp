#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/SeekDecoderDaemon.h>
#include <gtest/gtest.h>
#include <test/src/utils/TestWavFile.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace audioapi;
using namespace std::chrono_literals;

// NOLINTBEGIN

namespace {

constexpr uint32_t sampleRate = 48000;

/// Polls @p condition until it holds or @p timeout passes.
template <typename Condition>
bool eventually(Condition condition, std::chrono::milliseconds timeout = 2000ms) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    if (condition()) {
      return true;
    }
    std::this_thread::sleep_for(1ms);
  }
  return condition();
}

/// A daemon decoding a 2 s mono WAV, wired as AudioFileSourceNode wires it.
struct DaemonHarness {
  std::string path = ::testing::TempDir() + "seek-decoder-daemon.wav";
  std::shared_ptr<AudioFileDecoderState> state = std::make_shared<AudioFileDecoderState>();
  CommandSender commands;
  std::shared_ptr<FrameReceiver> frames;
  std::unique_ptr<SeekDecoderDaemon> daemon;

  DaemonHarness() {
    test::writeFloatWavFile(path, std::vector<float>(sampleRate * 2, 0.25F), sampleRate, 1);
    auto [frameSender, frameReceiver] =
        channels::spsc::channel<DecoderData, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>(
            FRAME_CHANNEL_CAPACITY);
    frames = std::make_shared<FrameReceiver>(std::move(frameReceiver));
    auto [commandSender, commandReceiver] =
        channels::spsc::channel<SeekRequest, COMMAND_OVERFLOW_STRATEGY, COMMAND_WAIT_STRATEGY>(
            COMMAND_CHANNEL_CAPACITY);
    commands = std::move(commandSender);
    daemon = std::make_unique<SeekDecoderDaemon>(
        SeekDecoderDaemonOptions{
            .source = decoding::LocalFileSource{.path = path, .sampleRate = 0},
            .contextSampleRate = static_cast<float>(sampleRate),
            .loop = false},
        state,
        std::move(commandReceiver),
        std::move(frameSender),
        frames);
  }

  ~DaemonHarness() {
    daemon.reset();
    std::remove(path.c_str());
  }

  /// Takes the chunks waiting in the frame channel: at most twice what it holds, so a daemon
  /// decoding as fast as they are taken never keeps this going.
  std::vector<DecoderData> drain() {
    std::vector<DecoderData> taken;
    DecoderData chunk;
    while (taken.size() < 2 * static_cast<size_t>(FRAME_CHANNEL_CAPACITY) &&
           frames->try_receive(chunk) == channels::spsc::ResponseStatus::SUCCESS) {
      taken.push_back(chunk);
    }
    return taken;
  }

  /// Waits for a paused daemon to fill the frame channel, then empties it. A daemon that kept
  /// decoding would refill it as it drains, so more would come out than it holds.
  void fillThenDrain() {
    std::this_thread::sleep_for(200ms);
    const auto drained = drain().size();
    ASSERT_GT(drained, 0U);
    ASSERT_LE(drained, static_cast<size_t>(FRAME_CHANNEL_CAPACITY));
  }

  /// What AudioFileSourceNode::seekToTime does.
  void seek(double seconds) {
    state->pendingOffloadedSeeks.fetch_add(1, std::memory_order_acq_rel);
    commands.send(SeekRequest{seconds});
    state->wakeDaemon();
  }

  /// What AudioFileSourceNode::start does for the daemon.
  void start() {
    state->isPaused.store(false, std::memory_order_release);
    state->wakeDaemon();
  }
};

} // namespace

TEST(SeekDecoderDaemonTest, PausedDaemonFillsTheChannelThenWaitsInsteadOfPolling) {
  DaemonHarness harness;
  ASSERT_TRUE(harness.daemon->isOpen());
  harness.fillThenDrain();

  // A polling daemon would refill the channel within one sleep (10 ms); a waiting one sends
  // nothing until it is woken.
  std::this_thread::sleep_for(100ms);
  EXPECT_TRUE(harness.drain().empty());
}

TEST(SeekDecoderDaemonTest, StartWakesAPausedDaemon) {
  DaemonHarness harness;
  harness.fillThenDrain();

  harness.start();
  EXPECT_TRUE(eventually([&] { return !harness.drain().empty(); }));
}

TEST(SeekDecoderDaemonTest, SeekWakesAPausedDaemon) {
  DaemonHarness harness;
  harness.fillThenDrain();

  // The daemon releases the seek gate once it has taken the seek. (The frames that follow are
  // not read here: the daemon drains stale frames from the same receiver just after it releases
  // the gate, and the channel takes one receiver at a time.)
  harness.seek(0.5);
  EXPECT_TRUE(eventually(
      [&] { return harness.state->pendingOffloadedSeeks.load(std::memory_order_acquire) == 0; }));
}

TEST(SeekDecoderDaemonTest, DestroyingAWaitingDaemonDoesNotHang) {
  // Leaked if the join hangs, so the detached thread never outlives what it uses.
  auto *harness = new DaemonHarness();
  harness->fillThenDrain();
  std::this_thread::sleep_for(50ms);

  auto destroyed = std::make_shared<std::atomic<bool>>(false);
  std::thread destroyer([harness, destroyed] {
    harness->daemon.reset();
    destroyed->store(true);
  });
  if (!eventually([&] { return destroyed->load(); })) {
    destroyer.detach();
    FAIL() << "the daemon's destructor did not return while it waited paused";
  }
  destroyer.join();
  delete harness;
}

// NOLINTEND
