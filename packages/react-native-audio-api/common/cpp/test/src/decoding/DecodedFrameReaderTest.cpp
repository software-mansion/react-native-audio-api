#include <audioapi/decoding/DecodedFrameReader.h>
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <utility>

namespace audioapi::decoding {

// NOLINTBEGIN

namespace {

constexpr float sampleRate = 48000.0F;
constexpr size_t bufferFrames = 4 * DecodedChunk::MAX_FRAMES;

/// A reader fed by hand-written chunks in place of a decoding daemon. Every sample carries its
/// frame's index in the stream (negated on the second channel), so a read shows which frames
/// it returned.
class DecodedFrameReaderTest : public ::testing::Test {
 protected:
  explicit DecodedFrameReaderTest(int channelCount = 1)
      : channelCount(static_cast<size_t>(channelCount)),
        destination(bufferFrames, channelCount, sampleRate) {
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
    for (size_t frame = 0; frame < frameCount; ++frame) {
      const auto value = static_cast<float>(firstFrame + frame);
      chunk.interleavedBuffer[frame * channelCount] = value;
      if (channelCount > 1) {
        chunk.interleavedBuffer[frame * channelCount + 1] = -value;
      }
    }
    ASSERT_EQ(frameSender->try_send(chunk), spsc::ResponseStatus::SUCCESS);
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
  std::unique_ptr<FrameSender> frameSender;
  std::unique_ptr<DecodedFrameReader> reader;
};

class StereoDecodedFrameReaderTest : public DecodedFrameReaderTest {
 protected:
  StereoDecodedFrameReaderTest() : DecodedFrameReaderTest(2) {}
};

TEST_F(DecodedFrameReaderTest, ReportsNothingWhileTheDaemonHasDecodedNothing) {
  EXPECT_EQ(reader->peekChunkType(), std::nullopt);
  EXPECT_EQ(reader->read(destination, 0, 64).count, 0U);
}

TEST_F(DecodedFrameReaderTest, SmallReadsContinueThroughOneChunk) {
  sendChunk(0, 128);

  EXPECT_EQ(reader->read(destination, 0, 50).count, 50U);
  expectFrames(0, 0, 50);
  EXPECT_EQ(reader->read(destination, 0, 50).count, 50U);
  expectFrames(0, 50, 50);
}

TEST_F(DecodedFrameReaderTest, ReadSpansSeveralChunks) {
  sendChunk(0, 128);
  sendChunk(128, 128);
  sendChunk(256, 128);

  EXPECT_EQ(reader->read(destination, 0, 300).count, 300U);
  expectFrames(0, 0, 300);

  EXPECT_EQ(reader->read(destination, 0, 128).count, 84U) << "only the third chunk's tail is left";
  expectFrames(0, 300, 84);
}

TEST_F(DecodedFrameReaderTest, ReadWritesAtTheDestinationOffset) {
  sendChunk(0, 128);
  destination.zero();

  EXPECT_EQ(reader->read(destination, 2, 100).count, 100U);

  EXPECT_EQ((*destination.getChannel(0))[1], 0.0F);
  expectFrames(2, 0, 100);
  EXPECT_EQ((*destination.getChannel(0))[102], 0.0F);
}

TEST_F(DecodedFrameReaderTest, ShortReadResumesOnceMoreIsDecoded) {
  sendChunk(0, 100);

  EXPECT_EQ(reader->read(destination, 0, 128).count, 100U);
  EXPECT_EQ(reader->peekChunkType(), std::nullopt);

  sendChunk(100, 128);
  EXPECT_EQ(reader->peekChunkType(), ChunkType::CONTINUOUS);
  EXPECT_EQ(reader->read(destination, 0, 128).count, 128U);
  expectFrames(0, 100, 128);
}

TEST_F(DecodedFrameReaderTest, ReadStopsInFrontOfASeek) {
  sendChunk(0, 128);
  sendChunk(5000, 128, ChunkType::SEEK_START, 2.5);

  EXPECT_EQ(reader->read(destination, 0, 200).count, 128U);
  expectFrames(0, 0, 128);

  EXPECT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  EXPECT_EQ(reader->read(destination, 0, 200).count, 0U) << "unacknowledged seek was read";
}

TEST_F(DecodedFrameReaderTest, AcknowledgedSeekReadsAsOrdinaryFrames) {
  sendChunk(5000, 128, ChunkType::SEEK_START, 2.5);
  sendChunk(5128, 128);

  ASSERT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  EXPECT_DOUBLE_EQ(reader->acknowledgeSeek(), 2.5);

  EXPECT_EQ(reader->peekChunkType(), ChunkType::CONTINUOUS);
  EXPECT_EQ(reader->read(destination, 0, 200).count, 200U);
  expectFrames(0, 5000, 200);
}

TEST_F(DecodedFrameReaderTest, EmptySeekStartIsStillReported) {
  sendChunk(0, 0, ChunkType::SEEK_START, 0.0);
  sendChunk(0, 128);

  ASSERT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
  reader->acknowledgeSeek();

  EXPECT_EQ(reader->read(destination, 0, 128).count, 128U);
  expectFrames(0, 0, 128);
}

TEST_F(DecodedFrameReaderTest, ReadRunsThroughALoopStartAndReportsWhereItIs) {
  sendChunk(200, 100);
  sendChunk(0, 128, ChunkType::LOOP_START);
  sendChunk(128, 128);

  const ReadResult result = reader->read(destination, 0, 300);

  EXPECT_EQ(result.count, 300U);
  EXPECT_EQ(result.framesBeforeLoopStart, 100U);
  expectFrames(0, 200, 100);
  expectFrames(100, 0, 200);
  EXPECT_EQ(reader->read(destination, 0, 10).framesBeforeLoopStart, std::nullopt)
      << "reported twice";
}

TEST_F(DecodedFrameReaderTest, LoopStartAtTheHeadIsReportedAtTheFirstFrame) {
  sendChunk(0, 128, ChunkType::LOOP_START);

  EXPECT_EQ(reader->peekChunkType(), ChunkType::LOOP_START);
  const ReadResult result = reader->read(destination, 0, 64);

  EXPECT_EQ(result.count, 64U);
  EXPECT_EQ(result.framesBeforeLoopStart, 0U);
}

TEST_F(DecodedFrameReaderTest, EndOfStreamShowsAfterTheLastFramesAndStays) {
  sendChunk(0, 100);
  sendEndOfStream();
  sendEndOfStream();

  EXPECT_EQ(reader->peekChunkType(), ChunkType::CONTINUOUS);
  EXPECT_EQ(reader->read(destination, 0, 128).count, 100U);

  EXPECT_EQ(reader->peekChunkType(), ChunkType::END_OF_STREAM);
  EXPECT_EQ(reader->read(destination, 0, 128).count, 0U);
  EXPECT_EQ(reader->peekChunkType(), ChunkType::END_OF_STREAM);
}

TEST_F(DecodedFrameReaderTest, DropCurrentChunkKeepsQueuedChunks) {
  sendChunk(0, 128);
  sendChunk(128, 128);
  ASSERT_EQ(reader->read(destination, 0, 28).count, 28U);

  reader->dropCurrentChunk();

  EXPECT_EQ(reader->read(destination, 0, 128).count, 128U);
  expectFrames(0, 128, 128);
}

TEST_F(DecodedFrameReaderTest, DrainDropsTheQueuedChunksButNotTheCurrentOne) {
  sendChunk(0, 100);
  sendChunk(100, 100);
  sendChunk(200, 100);
  ASSERT_EQ(reader->read(destination, 0, 40).count, 40U);

  reader->dropQueuedChunks();
  EXPECT_EQ(reader->read(destination, 0, 200).count, 60U);
  expectFrames(0, 40, 60);
  EXPECT_EQ(reader->peekChunkType(), std::nullopt);
}

TEST_F(DecodedFrameReaderTest, DropCurrentChunkClearsAnEndOfStreamSoASeekCanFollow) {
  sendEndOfStream();
  ASSERT_EQ(reader->peekChunkType(), ChunkType::END_OF_STREAM);

  reader->dropCurrentChunk();
  EXPECT_EQ(reader->peekChunkType(), std::nullopt);

  sendChunk(480, 128, ChunkType::SEEK_START, 0.01);
  EXPECT_EQ(reader->peekChunkType(), ChunkType::SEEK_START);
}

TEST_F(StereoDecodedFrameReaderTest, DeinterleavesAcrossChunkBoundaries) {
  sendChunk(0, 128);
  sendChunk(128, 128);

  EXPECT_EQ(reader->read(destination, 0, 70).count, 70U);
  expectFrames(0, 0, 70);
  EXPECT_EQ(reader->read(destination, 0, 150).count, 150U);
  expectFrames(0, 70, 150);
}

} // namespace

// NOLINTEND

} // namespace audioapi::decoding
