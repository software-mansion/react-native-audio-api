#include <audioapi/events/AudioEventPayloadMapping.hpp>
#include <audioapi/events/EventCaller.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>

#include <memory>

namespace audioapi {

namespace {
constexpr uint64_t FIRST_CALLBACK_ID = 123;
constexpr uint64_t ENDED_CALLBACK_ID = 77;
constexpr uint64_t ERROR_CALLBACK_ID = 88;
constexpr uint64_t POSITION_CALLBACK_ID = 19;

static_assert(EventPayloadFor<AudioEvent::ENDED, EmptyPayload>);
static_assert(EventPayloadFor<AudioEvent::CONTEXT_ERROR, EmptyPayload>);
static_assert(EventPayloadFor<AudioEvent::POSITION_CHANGED, DoubleValuePayload>);
static_assert(EventPayloadFor<AudioEvent::RECORDER_ERROR, StringPayload>);
static_assert(EventPayloadFor<AudioEvent::BUFFERING_STATE_CHANGE, BoolValuePayload>);
static_assert(!EventPayloadFor<AudioEvent::ENDED, StringPayload>);
static_assert(!EventPayloadFor<AudioEvent::RECORDER_ERROR, EmptyPayload>);
static_assert(!EventPayloadFor<AudioEvent::BUFFERING_STATE_CHANGE, EmptyPayload>);
} // namespace

TEST(EventCallerTest, AssignAndGetCallbackId) {
  auto eventDispatcher = std::make_shared<test::MockEventDispatcher>();
  EventCaller<AudioEvent::ENDED> eventCaller(eventDispatcher);

  eventCaller.assignCallbackId(FIRST_CALLBACK_ID);

  EXPECT_EQ(eventCaller.getCallbackId(), FIRST_CALLBACK_ID);
  EXPECT_TRUE(eventCaller.hasCallback());
}

TEST(EventCallerTest, DispatchEmptySkipsWithoutCallback) {
  auto eventDispatcher = std::make_shared<test::MockEventDispatcher>();
  EventCaller<AudioEvent::ENDED> eventCaller(eventDispatcher);

  EXPECT_CALL(*eventDispatcher, dispatchEvent(testing::_, testing::_, testing::_)).Times(0);

  EXPECT_FALSE(eventCaller.dispatchEmpty());
}

TEST(EventCallerTest, DispatchEmptyForwardsEventAndCallbackId) {
  auto eventDispatcher = std::make_shared<test::MockEventDispatcher>();
  EventCaller<AudioEvent::ENDED> eventCaller(eventDispatcher);
  eventCaller.assignCallbackId(ENDED_CALLBACK_ID);

  EXPECT_CALL(*eventDispatcher, dispatchEvent(AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));

  EXPECT_TRUE(eventCaller.dispatchEmpty());
}

TEST(EventCallerTest, DispatchForwardsPayload) {
  auto eventDispatcher = std::make_shared<test::MockEventDispatcher>();
  EventCaller<AudioEvent::RECORDER_ERROR> eventCaller(eventDispatcher);
  eventCaller.assignCallbackId(ERROR_CALLBACK_ID);

  EXPECT_CALL(
      *eventDispatcher, dispatchEvent(AudioEvent::RECORDER_ERROR, ERROR_CALLBACK_ID, testing::_))
      .WillOnce(testing::Invoke([](AudioEvent, uint64_t, AudioEventPayload payload) {
        auto *stringPayload = std::get_if<StringPayload>(&payload);
        EXPECT_NE(stringPayload, nullptr);
        EXPECT_EQ(stringPayload->name, "message");
        EXPECT_EQ(stringPayload->reason, "failed");
        return true;
      }));

  EXPECT_TRUE(eventCaller.dispatch(StringPayload{.name = "message", .reason = "failed"}));
}

TEST(EventCallerTest, UnregisterForwardsEventAndCallbackId) {
  auto eventDispatcher = std::make_shared<test::MockEventDispatcher>();
  EventCaller<AudioEvent::POSITION_CHANGED> eventCaller(eventDispatcher);
  eventCaller.assignCallbackId(POSITION_CALLBACK_ID);

  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::POSITION_CHANGED, POSITION_CALLBACK_ID))
      .Times(1);

  eventCaller.unregisterCallback();

  EXPECT_FALSE(eventCaller.hasCallback());
}

TEST(EventCallerTest, ReassigningSameCallbackIdKeepsHandlerRegistered) {
  auto eventDispatcher = std::make_shared<test::MockEventDispatcher>();
  EventCaller<AudioEvent::ENDED> eventCaller(eventDispatcher);
  eventCaller.assignCallbackId(ENDED_CALLBACK_ID);

  EXPECT_CALL(*eventDispatcher, removeListener(testing::_, testing::_)).Times(0);

  eventCaller.assignCallbackId(ENDED_CALLBACK_ID);

  EXPECT_EQ(eventCaller.getCallbackId(), ENDED_CALLBACK_ID);

  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID)).Times(1);
}

TEST(EventCallerTest, AssignCallbackIdUnregistersPreviousCallback) {
  auto eventDispatcher = std::make_shared<test::MockEventDispatcher>();

  testing::InSequence sequence;
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, FIRST_CALLBACK_ID)).Times(1);
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID)).Times(1);

  EventCaller<AudioEvent::ENDED> eventCaller(eventDispatcher);
  eventCaller.assignCallbackId(FIRST_CALLBACK_ID);
  eventCaller.assignCallbackId(ENDED_CALLBACK_ID);
  EXPECT_EQ(eventCaller.getCallbackId(), ENDED_CALLBACK_ID);
}

TEST(EventCallerTest, DestructorUnregistersAssignedCallback) {
  auto eventDispatcher = std::make_shared<test::MockEventDispatcher>();

  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::POSITION_CHANGED, POSITION_CALLBACK_ID))
      .Times(1);

  {
    EventCaller<AudioEvent::POSITION_CHANGED> eventCaller(eventDispatcher);
    eventCaller.assignCallbackId(POSITION_CALLBACK_ID);
  }
}

} // namespace audioapi
