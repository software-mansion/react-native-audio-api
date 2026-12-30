#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/DecodingDaemon.h>
#include <gtest/gtest.h>
#include <test/src/TestWavFile.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace audioapi::decoding {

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

struct ReadChunk {
  ChunkType state = ChunkType::CONTINUOUS;
  double seekTimestamp = 0.0;
};

/// A daemon decoding a 2 s mono WAV.
struct DaemonHarness {
  std::string path = test::testFilePath("seek-decoder-daemon.wav");
  std::unique_ptr<DecodingDaemon> daemon;

  DaemonHarness() {
    test::writeFloatWavFile(path, std::vector<float>(sampleRate * 2, 0.25F), sampleRate, 1);
    daemon = std::make_unique<DecodingDaemon>(DecodingDaemonOptions{
        .source = LocalFileSource{.path = path, .sampleRate = 0},
        .contextSampleRate = static_cast<float>(sampleRate),
        .loop = false});
  }

  ~DaemonHarness() {
    daemon.reset();
    std::remove(path.c_str());
  }

  /// Reads the chunks waiting in the frame channel: at most twice what it holds, so a daemon
  /// decoding as fast as they are taken never keeps this going. Nothing while a seek is pending.
  std::vector<ReadChunk> drain(size_t atMost = 2 * FRAME_CHANNEL_CAPACITY) {
    std::vector<ReadChunk> taken;
    DecodedFrameReader *reader = daemon->tryGetReader();
    if (reader == nullptr) {
      return taken;
    }
    DSPAudioBuffer destination(FRAMES_PER_CHUNK, 1, sampleRate);
    while (taken.size() < atMost) {
      const auto state = reader->peekChunkType();
      if (!state.has_value() || *state == ChunkType::END_OF_STREAM) {
        break;
      }
      ReadChunk chunk{.state = *state};
      if (*state == ChunkType::SEEK_START) {
        chunk.seekTimestamp = reader->acknowledgeSeek();
      }
      // Every chunk but the file's last is full, so this reads one.
      reader->read(destination, FRAMES_PER_CHUNK);
      taken.push_back(chunk);
    }
    return taken;
  }

  /// Waits for the daemon to fill the frame channel, then empties it. A daemon that kept
  /// decoding would refill it as it drains, so more would come out than it holds.
  void fillThenDrain() {
    std::this_thread::sleep_for(200ms);
    const auto drained = drain().size();
    ASSERT_GT(drained, 0U);
    ASSERT_LE(drained, FRAME_CHANNEL_CAPACITY);
  }

  /// What StreamSourceNode::seekToTime does for the daemon.
  void seek(double seconds) {
    daemon->requestSeek(seconds);
  }
};

} // namespace

TEST(DecodingDaemonTest, FullChannelIsRefilledOnceHalfOfItWasRead) {
  constexpr size_t half = FRAME_CHANNEL_CAPACITY / 2;
  DaemonHarness harness;
  ASSERT_TRUE(harness.daemon->isOpen());
  std::this_thread::sleep_for(200ms);

  ASSERT_EQ(harness.drain(half - 1).size(), half - 1);
  std::this_thread::sleep_for(50ms);
  // Nothing was added meanwhile. This reads past the half, which the next call notices.
  ASSERT_EQ(harness.drain().size(), half);

  EXPECT_TRUE(eventually([&] { return !harness.drain().empty(); }));
}

/// The daemon reuses the memory of chunks that were read, never of one that still is.
TEST(DecodingDaemonTest, ReadsEveryFrameInOrderWhileTheMemoryIsReused) {
  constexpr size_t frameCount = 5 * FRAME_CHANNEL_CAPACITY * FRAMES_PER_CHUNK + 100;
  constexpr uint16_t channelCount = 2;
  const std::string path = test::testFilePath("numbered-stereo.wav");
  std::vector<float> samples(frameCount * channelCount);
  for (size_t frame = 0; frame < frameCount; ++frame) {
    samples[2 * frame] = static_cast<float>(frame);
    samples[2 * frame + 1] = -static_cast<float>(frame);
  }
  test::writeFloatWavFile(path, samples, sampleRate, channelCount);
  DecodingDaemon daemon(
      DecodingDaemonOptions{
          .source = LocalFileSource{.path = path, .sampleRate = 0},
          .contextSampleRate = static_cast<float>(sampleRate),
          .loop = false});
  ASSERT_TRUE(daemon.isOpen());

  DSPAudioBuffer destination(100, channelCount, sampleRate);
  size_t frame = 0;
  ASSERT_TRUE(eventually([&] {
    DecodedFrameReader *reader = daemon.tryGetReader();
    while (const size_t count = reader->read(destination, 100)) {
      for (size_t i = 0; i < count; ++i, ++frame) {
        if ((*destination.getChannel(0))[i] != static_cast<float>(frame) ||
            (*destination.getChannel(1))[i] != -static_cast<float>(frame)) {
          ADD_FAILURE() << "wrong frame at " << frame;
          return true;
        }
      }
      reader = daemon.tryGetReader();
    }
    return reader->hasEnded();
  }));
  std::remove(path.c_str());
  EXPECT_EQ(frame, frameCount);
}

TEST(DecodingDaemonTest, SeekWakesTheDaemon) {
  DaemonHarness harness;
  harness.fillThenDrain();

  harness.seek(0.5);
  EXPECT_TRUE(eventually([&] { return harness.daemon->tryGetReader() != nullptr; }));
}

TEST(DecodingDaemonTest, SeekBurstReleasesTheGateAndLandsOnTheLastTarget) {
  DaemonHarness harness;
  harness.fillThenDrain();

  // A scrub sends seeks faster than the daemon wakes to take them: none may keep the gate set.
  constexpr int seekCount = 256;
  constexpr double lastTarget = 1.5;
  for (int i = 0; i < seekCount - 1; ++i) {
    harness.seek(0.001 * i);
  }
  harness.seek(lastTarget);

  ASSERT_TRUE(eventually([&] { return harness.daemon->tryGetReader() != nullptr; }));

  std::vector<ReadChunk> chunks;
  ASSERT_TRUE(eventually([&] {
    chunks = harness.drain();
    return !chunks.empty();
  }));
  EXPECT_EQ(chunks.front().state, ChunkType::SEEK_START);
  EXPECT_DOUBLE_EQ(chunks.front().seekTimestamp, lastTarget);
}

TEST(DecodingDaemonTest, SeekDropsTheFramesLeftOfAPartlyReadChunk) {
  DaemonHarness harness;
  DSPAudioBuffer destination(FRAMES_PER_CHUNK, 1, sampleRate);
  DecodedFrameReader *reader = harness.daemon->tryGetReader();
  ASSERT_NE(reader, nullptr);
  ASSERT_TRUE(eventually([&] { return reader->peekChunkType().has_value(); }));
  ASSERT_EQ(reader->read(destination, 10), 10U);

  harness.seek(0.5);
  ASSERT_TRUE(eventually([&] {
    reader = harness.daemon->tryGetReader();
    return reader != nullptr;
  }));
  ASSERT_TRUE(eventually([&] { return reader->peekChunkType().has_value(); }));
  EXPECT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  EXPECT_DOUBLE_EQ(reader->acknowledgeSeek(), 0.5);
}

TEST(DecodingDaemonTest, LoopRestartIsMarkedAsALoopNotASeek) {
  DaemonHarness harness;
  harness.daemon->setLoop(true);

  std::vector<ReadChunk> chunks;
  ASSERT_TRUE(eventually([&] {
    for (const ReadChunk &chunk : harness.drain()) {
      chunks.push_back(chunk);
    }
    return std::ranges::any_of(
        chunks, [](const ReadChunk &chunk) { return chunk.state == ChunkType::LOOP_START; });
  }));
  EXPECT_TRUE(std::ranges::none_of(chunks, [](const ReadChunk &chunk) {
    return chunk.state == ChunkType::SEEK_START;
  }));
}

/// The audio thread must still drop what it holds from before the seek.
TEST(DecodingDaemonTest, SeekToTheEndOfALoopingFileIsMarkedAsASeekToTheStart) {
  DaemonHarness harness;
  harness.daemon->setLoop(true);
  harness.fillThenDrain();

  harness.seek(2.0);
  ASSERT_TRUE(eventually([&] { return harness.daemon->tryGetReader() != nullptr; }));

  std::vector<ReadChunk> chunks;
  ASSERT_TRUE(eventually([&] {
    chunks = harness.drain();
    return !chunks.empty();
  }));
  EXPECT_EQ(chunks.front().state, ChunkType::SEEK_START);
  EXPECT_DOUBLE_EQ(chunks.front().seekTimestamp, 0.0);
}

TEST(DecodingDaemonTest, RejectsASourceWithMoreChannelsThanAChunkHolds) {
  constexpr uint16_t channelCount = MAX_CHANNEL_COUNT + 1;
  const std::string path = test::testFilePath("too-many-channels.wav");
  test::writeFloatWavFile(
      path, std::vector<float>(sampleRate * channelCount, 0.25F), sampleRate, channelCount);

  DecodingDaemon daemon(
      DecodingDaemonOptions{
          .source = LocalFileSource{.path = path, .sampleRate = 0},
          .contextSampleRate = static_cast<float>(sampleRate),
          .loop = false});
  std::remove(path.c_str());

  EXPECT_FALSE(daemon.isOpen());
}

TEST(DecodingDaemonTest, DestroyingAWaitingDaemonDoesNotHang) {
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

} // namespace audioapi::decoding
