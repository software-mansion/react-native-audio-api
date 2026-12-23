#include <test/src/core/sources/streamSource/StreamSourceNodeTest.h>

#include <future>
#include <memory>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Situation: a source is stopped, but JS has not garbage-collected its node yet.
/// Expected: its decoding thread and about 4 MB of buffers are released.
TEST_F(StreamSourceNodeTest, StoppingReleasesTheDecoder) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);
  streamSource->stop(0);
  ASSERT_TRUE(holdsDecoder(*streamSource));

  renderUntilEnded(*streamSource);

  ASSERT_TRUE(streamSource->isFinished());
  EXPECT_FALSE(holdsDecoder(*streamSource));
}

/// Situation: the user skips a song, or leaves the screen, while it plays or is paused.
/// Expected: the tag stops and disconnects the source, and its decoder is released at once.
TEST_F(StreamSourceNodeTest, DisposingReleasesTheDecoder) {
  for (const bool isPaused : {false, true}) {
    SCOPED_TRACE(isPaused ? "paused" : "playing");
    auto *streamSource = addNumberedStreamSource(30000, {});
    waitForDecoder(*streamSource);
    streamSource->start(0);
    renderQuanta(4);
    if (isPaused) {
      streamSource->pause();
      renderQuanta(1);
    }

    streamSource->stop(0);
    ASSERT_TRUE(graph->removeEdge(streamSourceControlNode, destinationControlNode).is_ok());
    renderQuanta(4);

    EXPECT_TRUE(streamSource->isFinished());
    EXPECT_FALSE(holdsDecoder(*streamSource));
  }
}

/// Situation: a playlist preloads the next song, and the user skips it before it ever plays.
/// Current: stop() is ignored until the first start(). Not covered in JS, which never stops a node.
/// Expected: stopping a source that never started releases its decoder too.
TEST_F(StreamSourceNodeTest, StoppingANeverStartedSourceReleasesTheDecoder) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  // The tag connects a source when it first plays.
  ASSERT_TRUE(graph->removeEdge(streamSourceControlNode, destinationControlNode).is_ok());
  renderQuanta(1);

  streamSource->stop(0);
  renderQuanta(4);

  EXPECT_FALSE(holdsDecoder(*streamSource));
}

/// Situation: the song ended, and the user leaves the screen instead of replaying it.
/// Expected: the decoder, kept for a replay, is released once the source is stopped.
TEST_F(StreamSourceNodeTest, StoppingAfterTheEndReleasesTheDecoder) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);
  renderUntilEnded(*streamSource);
  ASSERT_TRUE(streamSource->hasEnded());

  streamSource->stop(0);
  renderQuanta(4);

  EXPECT_TRUE(streamSource->isFinished());
  EXPECT_FALSE(holdsDecoder(*streamSource));
}

/// Situation: the song ended, and the player stays on screen for an hour.
/// Expected: no decoding thread wakes up every 10 ms and drains the battery.
TEST_F(StreamSourceNodeTest, EndedSourceLetsItsDecoderSleep) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);
  renderQuanta(1);
  ASSERT_TRUE(isDecoderAwake(*streamSource));

  renderUntilEnded(*streamSource);

  ASSERT_TRUE(streamSource->hasEnded());
  EXPECT_FALSE(isDecoderAwake(*streamSource));
}

/// Situation: the song ended, and JS garbage-collects its node.
/// Expected: the node leaves the graph. Nobody can start it again, so keeping it would be a leak.
TEST_F(StreamSourceNodeTest, CollectedSourceLeavesTheGraphAfterItsEnd) {
  // Held by the graph's JS side and by its audio side, besides this test.
  constexpr long HELD_BY_BOTH_SIDES = 3;
  auto *streamSource = addNumberedStreamSource(1000, {});
  const auto handle = streamSourceControlNode->handle;
  streamSource->start(0);
  renderUntilEnded(*streamSource);
  ASSERT_TRUE(streamSource->hasEnded());
  ASSERT_EQ(handle.use_count(), HELD_BY_BOTH_SIDES);

  ASSERT_TRUE(graph->removeNode(streamSourceControlNode).is_ok());
  renderUntil([&](const std::vector<long> &) { return handle.use_count() < HELD_BY_BOTH_SIDES; });

  EXPECT_LT(handle.use_count(), HELD_BY_BOTH_SIDES) << "the audio side still holds the node";
}

/// Situation: many nodes finish at once, so the queue that destroys them is full.
/// Expected: the decoder waits for room: destroying it on the audio thread would block the sound.
TEST_F(StreamSourceNodeTest, FinishedSourceKeepsTheDecoderUntilTheDisposerHasRoom) {
  struct BlocksDisposer {
    std::promise<void> &entered;
    std::future<void> released;
    ~BlocksDisposer() {
      entered.set_value();
      released.wait();
    }
  };

  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);
  std::vector<long> heard;
  renderQuantumInto(heard);

  auto *disposer = context->getDisposer();
  std::promise<void> entered;
  std::promise<void> release;
  disposer->dispose(
      std::unique_ptr<BlocksDisposer>(new BlocksDisposer{entered, release.get_future()}));
  entered.get_future().wait();
  while (disposer->dispose(std::make_unique<int>(0))) {}

  streamSource->stop(0);
  renderUntilEnded(*streamSource);
  const bool finishedWhileFull = streamSource->isFinished();
  for (int quantum = 0; quantum < 4; ++quantum) {
    renderQuantumInto(heard);
  }
  const bool keptWhileFull = holdsDecoder(*streamSource);
  // Before any assertion: the context's teardown waits for the disposer's thread.
  release.set_value();

  EXPECT_TRUE(finishedWhileFull);
  EXPECT_TRUE(keptWhileFull);
  renderUntil([&](const std::vector<long> &) { return !holdsDecoder(*streamSource); });
  EXPECT_FALSE(holdsDecoder(*streamSource));
}

} // namespace audioapi

// NOLINTEND
