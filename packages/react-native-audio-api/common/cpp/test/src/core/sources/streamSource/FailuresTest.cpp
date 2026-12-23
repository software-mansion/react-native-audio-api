#include <test/src/core/sources/streamSource/FakeDecoders.h>
#include <test/src/core/sources/streamSource/StreamSourceNodeTest.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <future>
#include <memory>
#include <thread>

// NOLINTBEGIN

namespace audioapi {

/// Situation: the file is damaged or unsupported, or its link expired before a replay.
/// Current: the node plays, then buffers, forever. JS only reports HTTP errors of the first load.
/// Expected: the node says neither.
TEST_F(StreamSourceNodeTest, SourceThatDidNotOpenNeitherPlaysNorBuffers) {
  auto *streamSource = addStreamSourceForPath({});
  streamSource->assignOnBufferingStateChangeCallbackId(1);
  streamSource->start(0);

  renderQuanta(SAMPLE_RATE / RENDER_QUANTUM_SIZE);

  EXPECT_FALSE(streamSource->isPlaying());
  EXPECT_FALSE(streamSource->isBuffering());
}

/// Situation: the user drags the playhead of a song that could not be opened.
/// Expected: silence, and no crash over its unknown duration.
TEST_F(StreamSourceNodeTest, SeekInASourceThatDidNotOpenIsHarmless) {
  auto *streamSource = addStreamSourceForPath({});
  EXPECT_EQ(streamSource->getDuration(), 0.0);
  streamSource->start(0);

  streamSource->seekToTime(10.0);

  EXPECT_TRUE(isSilent(renderQuanta(8)));
}

/// Situation: the phone loses its connection in the middle of a song.
/// Current: it looks like the end: a playlist skips on, a loop restarts. Not covered in JS.
/// Expected: the node does not report the end.
TEST_F(StreamSourceNodeTest, LostConnectionIsNotTheEndOfTheTrack) {
  constexpr size_t READABLE_FRAMES = 1000;
  auto *streamSource = addNumberedStreamSource(30000, {});
  replaceDecoder(*streamSource, std::make_unique<FailingDecoder>(SAMPLE_RATE, READABLE_FRAMES));
  streamSource->start(0);
  ASSERT_GE(renderUntilHeard(READABLE_FRAMES).size(), READABLE_FRAMES);

  // Long enough for the decoder to report the failure and for the node to act on it.
  for (int quantum = 0; quantum < 64 && !streamSource->hasEnded(); ++quantum) {
    renderQuanta(1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  EXPECT_FALSE(streamSource->hasEnded());
}

/// Situation: the server takes seconds to answer (here, a named pipe nobody writes to).
/// Current: the constructor opens it on the JS thread: the app freezes. Not covered in JS.
/// Expected: the constructor returns at once.
TEST_F(StreamSourceNodeTest, SlowSourceDoesNotBlockTheThreadThatCreatesTheNode) {
  ASSERT_EQ(::mkfifo(path.c_str(), 0600), 0);

  auto created = std::async(std::launch::async, [this] {
    StreamSourceOptions options;
    options.source = decoding::LocalFileSource{.path = path};
    return std::make_unique<StreamSourceNode>(context, options);
  });
  const bool createdAtOnce =
      created.wait_for(std::chrono::milliseconds(500)) == std::future_status::ready;

  // Lets every pending open return, until the node, which waits for its decoder, is destroyed.
  std::atomic<bool> isDestroyed{false};
  std::thread server([&] {
    while (!isDestroyed.load()) {
      const int pipe = ::open(path.c_str(), O_WRONLY | O_NONBLOCK);
      if (pipe >= 0) {
        ::close(pipe);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  });
  created.get().reset();
  isDestroyed.store(true);
  server.join();

  EXPECT_TRUE(createdAtOnce);
}

} // namespace audioapi

// NOLINTEND
