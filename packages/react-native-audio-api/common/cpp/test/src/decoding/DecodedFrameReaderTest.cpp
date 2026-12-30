#include <audioapi/decoding/DecodedFrameReader.h>
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <utility>

namespace audioapi::decoding {

// NOLINTBEGIN

namespace {

constexpr float sampleRate = 48000.0F;
constexpr size_t bufferFrames = 512;

/// A reader fed by hand-written chunks in place of a decoding daemon. Every sample carries its
/// frame's index in the stream (negated on the second channel), so a read shows which frames
/// it returned.
class DecodedFrameReaderTest : public ::testing::Test {
 protected:
  explicit DecodedFrameReaderTest(int channelCount = 1)
      : channelCount(static_cast<size_t>(channelCount)),
        destination(bufferFrames, channelCount, sampleRate) {
    pool.allocate(128, channelCount, sampleRate);
    auto [sender, receiver] =
        spsc::channel<DecodedChunk, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>(
            FRAME_CHANNEL_CAPACITY);
    frameSender = std::make_unique<FrameSender>(std::move(sender));
    reader = std::make_unique<DecodedFrameReader>(std::move(receiver));
  }

  void sendChunk(
      size_t firstFrame,
      size_t frameCount,
      ChunkType state = ChunkType::CONTINUOUS,
      double seekPosition = 0.0) {
    DecodedChunk chunk;
    chunk.size = frameCount;
    chunk.state = state;
    chunk.seekPosition = seekPosition;
    chunk.buffer = pool.tryAcquire();
    for (size_t frame = 0; frame < frameCount; ++frame) {
      const auto value = static_cast<float>(firstFrame + frame);
      (*chunk.buffer->getChannel(0))[frame] = value;
      if (channelCount > 1) {
        (*chunk.buffer->getChannel(1))[frame] = -value;
      }
    }
    ASSERT_EQ(frameSender->try_send(std::move(chunk)), spsc::ResponseStatus::SUCCESS);
  }

  void sendEndOfStream() {
    sendChunk(0, 0, ChunkType::END_OF_STREAM);
  }

  /// Expects @p frameCount frames at @p destinationOffset to be the stream's frames from
  /// @p firstFrame on.
  void expectFrames(size_t destinationOffset, size_t firstFrame, size_t frameCount) {
    for (size_t frame = 0; frame < frameCount; ++frame) {
      const auto expected = static_cast<float>(firstFrame + frame);
      ASSERT_EQ((*destination.getChannel(0))[destinationOffset + frame], expected)
          << "frame " << frame;
      if (channelCount > 1) {
        ASSERT_EQ((*destination.getChannel(1))[destinationOffset + frame], -expected)
            << "frame " << frame;
      }
    }
  }

  size_t channelCount;
  DSPAudioBuffer destination;
  AudioBufferPool<FRAME_CHANNEL_CAPACITY + 1> pool;
  std::unique_ptr<FrameSender> frameSender;
  std::unique_ptr<DecodedFrameReader> reader;
};

class StereoDecodedFrameReaderTest : public DecodedFrameReaderTest {
 protected:
  StereoDecodedFrameReaderTest() : DecodedFrameReaderTest(2) {}
};

TEST_F(DecodedFrameReaderTest, ReportsNothingWhileTheDaemonHasDecodedNothing) {
  EXPECT_EQ(reader->peekChunkType(), std::nullopt);
  EXPECT_EQ(reader->read(destination, 64), 0U);
}

TEST_F(DecodedFrameReaderTest, SmallReadsContinueThroughOneChunk) {
  sendChunk(0, 128);

  EXPECT_EQ(reader->read(destination, 50), 50U);
  expectFrames(0, 0, 50);
  EXPECT_EQ(reader->read(destination, 50), 50U);
  expectFrames(0, 50, 50);
}

TEST_F(DecodedFrameReaderTest, ReadSpansSeveralChunks) {
  sendChunk(0, 128);
  sendChunk(128, 128);
  sendChunk(256, 128);

  EXPECT_EQ(reader->read(destination, 300), 300U);
  expectFrames(0, 0, 300);

  EXPECT_EQ(reader->read(destination, 128), 84U) << "only the third chunk's tail is left";
  expectFrames(0, 300, 84);
}

TEST_F(DecodedFrameReaderTest, ShortReadResumesOnceMoreIsDecoded) {
  sendChunk(0, 100);

  EXPECT_EQ(reader->read(destination, 128), 100U);
  EXPECT_EQ(reader->peekChunkType(), std::nullopt);

  sendChunk(100, 128);
  EXPECT_EQ(reader->peekChunkType(), ChunkType::CONTINUOUS);
  EXPECT_EQ(reader->read(destination, 128), 128U);
  expectFrames(0, 100, 128);
}

TEST_F(DecodedFrameReaderTest, ReadStopsInFrontOfASeek) {
  sendChunk(0, 128);
  sendChunk(5000, 128, ChunkType::SEEK_START, 2.5);

  EXPECT_EQ(reader->read(destination, 200), 128U);
  expectFrames(0, 0, 128);

  EXPECT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  EXPECT_EQ(reader->read(destination, 200), 0U) << "unacknowledged seek was read";
}

TEST_F(DecodedFrameReaderTest, AcknowledgedSeekReadsAsOrdinaryFrames) {
  sendChunk(5000, 128, ChunkType::SEEK_START, 2.5);
  sendChunk(5128, 128);

  ASSERT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  EXPECT_DOUBLE_EQ(reader->acknowledgeSeek(), 2.5);

  EXPECT_EQ(reader->peekChunkType(), ChunkType::CONTINUOUS);
  EXPECT_EQ(reader->read(destination, 200), 200U);
  expectFrames(0, 5000, 200);
}

TEST_F(DecodedFrameReaderTest, EmptySeekStartIsStillReported) {
  sendChunk(0, 0, ChunkType::SEEK_START, 0.0);
  sendChunk(0, 128);

  ASSERT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  reader->acknowledgeSeek();

  EXPECT_EQ(reader->read(destination, 128), 128U);
  expectFrames(0, 0, 128);
}

TEST_F(DecodedFrameReaderTest, PositionCountsBackOverALoopStart) {
  sendChunk(200, 100);
  sendChunk(0, 128, ChunkType::LOOP_START);
  sendChunk(128, 128);
  const auto positionInFrames = [&](double framesBack) {
    return reader->getPosition(framesBack, sampleRate) * sampleRate;
  };

  EXPECT_EQ(reader->read(destination, 300), 300U);
  expectFrames(0, 200, 100);
  expectFrames(100, 0, 200);

  EXPECT_NEAR(positionInFrames(0), 200, 1e-6);
  EXPECT_NEAR(positionInFrames(200), 0, 1e-6);
  EXPECT_NEAR(positionInFrames(210), 90, 1e-6);
  EXPECT_NEAR(positionInFrames(310), 90, 1e-6) << "several restarts back";
}

TEST_F(DecodedFrameReaderTest, PositionCountsFromTheSeek) {
  sendChunk(5000, 128, ChunkType::SEEK_START, 2.5);
  sendChunk(0, 128, ChunkType::LOOP_START);
  ASSERT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  reader->acknowledgeSeek();

  EXPECT_EQ(reader->read(destination, 100), 100U);
  EXPECT_NEAR(reader->getPosition(40, sampleRate), 2.5 + 60 / sampleRate, 1e-9);

  EXPECT_EQ(reader->read(destination, 100), 100U);
  EXPECT_NEAR(reader->getPosition(100, sampleRate), 2.5 + 100 / sampleRate, 1e-9);
}

TEST_F(DecodedFrameReaderTest, EndOfStreamShowsAfterTheLastFramesAndStays) {
  sendChunk(0, 100);
  sendEndOfStream();
  sendEndOfStream();

  EXPECT_EQ(reader->peekChunkType(), ChunkType::CONTINUOUS);
  EXPECT_EQ(reader->read(destination, 128), 100U);

  EXPECT_EQ(reader->peekChunkType(), ChunkType::END_OF_STREAM);
  EXPECT_EQ(reader->read(destination, 128), 0U);
  EXPECT_EQ(reader->peekChunkType(), ChunkType::END_OF_STREAM);
}

TEST_F(DecodedFrameReaderTest, DropCurrentChunkKeepsQueuedChunks) {
  sendChunk(0, 128);
  sendChunk(128, 128);
  ASSERT_EQ(reader->read(destination, 28), 28U);

  reader->dropCurrentChunk();

  EXPECT_EQ(reader->read(destination, 128), 128U);
  expectFrames(0, 128, 128);
}

TEST_F(DecodedFrameReaderTest, DrainDropsTheQueuedChunksButNotTheCurrentOne) {
  sendChunk(0, 100);
  sendChunk(100, 100);
  sendChunk(200, 100);
  ASSERT_EQ(reader->read(destination, 40), 40U);

  reader->dropQueuedChunks();
  EXPECT_EQ(reader->read(destination, 200), 60U);
  expectFrames(0, 40, 60);
  EXPECT_EQ(reader->peekChunkType(), std::nullopt);
}

TEST_F(DecodedFrameReaderTest, DropCurrentChunkClearsAnEndOfStreamSoASeekCanFollow) {
  sendEndOfStream();
  ASSERT_EQ(reader->peekChunkType(), ChunkType::END_OF_STREAM);

  reader->dropCurrentChunk();
  EXPECT_EQ(reader->peekChunkType(), std::nullopt);
  EXPECT_TRUE(reader->isAwaitingSeek());

  sendChunk(480, 128, ChunkType::SEEK_START, 0.01);
  EXPECT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  EXPECT_TRUE(reader->isAwaitingSeek());
  reader->acknowledgeSeek();
  EXPECT_FALSE(reader->isAwaitingSeek());
}

TEST_F(DecodedFrameReaderTest, RefillIsDueOnceHalfTheChannelIsTaken) {
  constexpr size_t half = FRAME_CHANNEL_CAPACITY / 2;
  for (size_t chunk = 0; chunk < FRAME_CHANNEL_CAPACITY - 1; ++chunk) {
    sendChunk(0, 10);
  }

  reader->read(destination, (half - 1) * 10);
  EXPECT_FALSE(reader->takeRefillDue());
  reader->read(destination, 1);
  EXPECT_TRUE(reader->takeRefillDue());
  EXPECT_FALSE(reader->takeRefillDue()) << "reported twice";
}

TEST_F(StereoDecodedFrameReaderTest, DeinterleavesAcrossChunkBoundaries) {
  sendChunk(0, 128);
  sendChunk(128, 128);

  EXPECT_EQ(reader->read(destination, 70), 70U);
  expectFrames(0, 0, 70);
  EXPECT_EQ(reader->read(destination, 150), 150U);
  expectFrames(0, 70, 150);
}

} // namespace

// NOLINTEND

} // namespace audioapi::decoding
