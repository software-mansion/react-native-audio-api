#include <audioapi/core/utils/StateChangeDispatcher.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>

#include <memory>

using namespace audioapi;

// NOLINTBEGIN

TEST(StateChangeDispatcherTest, SkipsAStateThatJsAlreadyKnows) {
  constexpr uint64_t kCallbackId = 42;
  auto registry = std::make_shared<test::MockEventDispatcher>();
  StateChangeDispatcher dispatcher(registry);
  dispatcher.assignCallbackId(kCallbackId);

  EXPECT_CALL(*registry, dispatchEvent(AudioEvent::STATE_CHANGE, kCallbackId, testing::_)).Times(2);

  dispatcher.dispatch(ContextState::SUSPENDED); // the initial state
  dispatcher.dispatch(ContextState::RUNNING);
  dispatcher.dispatch(ContextState::RUNNING);
  dispatcher.dispatch(ContextState::SUSPENDED);
}

// NOLINTEND
