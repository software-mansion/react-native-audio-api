#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/graph/ControlNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>

#include <chrono>
#include <future>
#include <limits>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>

using namespace audioapi;

// NOLINTBEGIN

namespace {

constexpr float kSampleRate = 44100;
constexpr size_t kLength = 4 * RENDER_QUANTUM_SIZE;
constexpr size_t kSuspendFrame = 2 * RENDER_QUANTUM_SIZE;
/// Inside the quantum that ends at kSuspendFrame, so rounding up gives exactly that frame.
constexpr double kSuspendTime = (kSuspendFrame - 64) / kSampleRate;
constexpr auto kTimeout = std::chrono::seconds(5);

std::shared_ptr<OfflineAudioContext> makeContext() {
  return std::make_shared<OfflineAudioContext>(
      1, kLength, kSampleRate, std::make_shared<test::MockEventDispatcher>());
}

/// Runs @p call the way the HostObject does, without its JS promise. Returns whether the context
/// accepted it.
template <typename F>
bool accepts(OfflineAudioContext &context, F &&call) {
  bool accepted = false;
  context.runLifecycleOperation([&] { accepted = call().is_ok(); });
  return accepted;
}

bool resume(OfflineAudioContext &context) {
  return accepts(context, [&] { return context.resume(); });
}

bool suspend(
    OfflineAudioContext &context,
    double when,
    OfflineAudioContext::OnStateReached onSuspended) {
  return accepts(context, [&] { return context.suspend(when, std::move(onSuspended)); });
}

bool startRendering(OfflineAudioContext &context, OfflineAudioContext::OnRendered onRendered) {
  return accepts(context, [&] { return context.startRendering(std::move(onRendered)); });
}

/// The state a context was in when a callback ran, for the test thread to wait for. Declare it
/// before the context, whose destructor joins the render thread that records it.
class ReachedState {
 public:
  void record(const OfflineAudioContext &context) {
    state_.set_value(context.getState());
  }
  ContextState wait() {
    if (future_.wait_for(kTimeout) != std::future_status::ready) {
      throw std::runtime_error("The callback did not run.");
    }
    return future_.get();
  }

 private:
  std::promise<ContextState> state_;
  std::future<ContextState> future_ = state_.get_future();
};

} // namespace

TEST(OfflineAudioContextTest, CallbacksRunOnceTheStateIsReached) {
  ReachedState suspended;
  ReachedState rendered;
  auto context = makeContext();
  size_t renderedLength = 0;
  EXPECT_EQ(context->getState(), ContextState::SUSPENDED);

  ASSERT_TRUE(suspend(*context, kSuspendTime, [&] { suspended.record(*context); }));
  ASSERT_TRUE(startRendering(*context, [&](const std::shared_ptr<AudioBuffer> &buffer) {
    renderedLength = buffer->getSize();
    rendered.record(*context);
  }));

  EXPECT_EQ(suspended.wait(), ContextState::SUSPENDED);
  EXPECT_EQ(context->getCurrentSampleFrame(), kSuspendFrame);

  ASSERT_TRUE(resume(*context));
  EXPECT_EQ(rendered.wait(), ContextState::CLOSED);
  EXPECT_EQ(renderedLength, kLength);
}

TEST(OfflineAudioContextTest, RejectsCallsThatDoNotFitTheState) {
  ReachedState suspended;
  ReachedState rendered;
  auto context = makeContext();
  const auto unexpected = [] {
    ADD_FAILURE() << "A rejected call ran its callback.";
  };

  EXPECT_FALSE(resume(*context));
  EXPECT_FALSE(suspend(*context, 0, unexpected));
  EXPECT_FALSE(suspend(*context, kLength / kSampleRate, unexpected));
  EXPECT_FALSE(suspend(*context, -kSuspendTime, unexpected));
  EXPECT_FALSE(suspend(*context, std::numeric_limits<double>::infinity(), unexpected));
  EXPECT_FALSE(suspend(*context, std::numeric_limits<double>::quiet_NaN(), unexpected));

  ASSERT_TRUE(suspend(*context, kSuspendTime, [&] { suspended.record(*context); }));
  EXPECT_FALSE(suspend(*context, kSuspendTime, unexpected));

  ASSERT_TRUE(startRendering(*context, [&](const auto &) { rendered.record(*context); }));
  EXPECT_FALSE(startRendering(*context, [&](const auto &) { unexpected(); }));
  suspended.wait();
  EXPECT_FALSE(suspend(*context, kSuspendTime, unexpected));

  ASSERT_TRUE(resume(*context));
  rendered.wait();
  EXPECT_FALSE(resume(*context));
  EXPECT_FALSE(suspend(*context, kSuspendTime, unexpected));
}

TEST(OfflineAudioContextTest, ResumeWhileRunningIsAccepted) {
  auto context = makeContext();
  bool resumedTwice = false;
  context->runLifecycleOperation([&] {
    // One operation, so that the rendering cannot finish between the two calls.
    ASSERT_TRUE(context->startRendering([](const auto &) {}).is_ok());
    resumedTwice = context->resume().is_ok() && context->resume().is_ok();
    EXPECT_EQ(context->getState(), ContextState::RUNNING);
  });
  EXPECT_TRUE(resumedTwice);
}

// The JS promise behind the callback owns the context, and may be all that is left of it.
TEST(OfflineAudioContextTest, LastCallbackMayDestroyTheContext) {
  auto context = makeContext();
  std::weak_ptr<OfflineAudioContext> observedContext = context;
  std::promise<void> released;
  ASSERT_TRUE(startRendering(
      *context, [context, gate = released.get_future().share()](const auto &) { gate.wait(); }));

  context.reset();
  EXPECT_FALSE(observedContext.expired());
  released.set_value();

  const auto deadline = std::chrono::steady_clock::now() + kTimeout;
  while (!observedContext.expired() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::yield();
  }
  EXPECT_TRUE(observedContext.expired());
}

TEST(OfflineAudioContextTest, DestroyingASuspendedContextEndsItsRenderThread) {
  ReachedState suspended;
  auto context = makeContext();
  ASSERT_TRUE(suspend(*context, kSuspendTime, [&] { suspended.record(*context); }));
  ASSERT_TRUE(startRendering(*context, [](const auto &) {
    ADD_FAILURE() << "An unfinished rendering was reported as done.";
  }));
  suspended.wait();

  context.reset();
}

// Hangs when nothing drains the graph's bounded queues.
TEST(OfflineAudioContextTest, GraphCanChangeAfterRendering) {
  ReachedState rendered;
  auto context = makeContext();
  ASSERT_TRUE(startRendering(*context, [&](const auto &) { rendered.record(*context); }));
  rendered.wait();

  constexpr int kMoreThanTheQueuesHold = 3000;
  for (int i = 0; i < kMoreThanTheQueuesHold; ++i) {
    graph::ControlNode gain(
        context->getGraph(), std::make_unique<GainNode>(context->getSampleRate(), GainOptions()));
  }
}

// NOLINTEND
