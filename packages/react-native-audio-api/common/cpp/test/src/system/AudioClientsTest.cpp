#include <audioapi/system/AudioClients.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <test/src/MockAudioEventHandlerRegistry.h>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <thread>

using namespace audioapi;

namespace {

bool broadcast(AudioClients &clients) {
  return clients.broadcastEvent(AudioEvent::ROUTE_CHANGE, EmptyPayload{});
}

} // namespace

TEST(AudioClientsTest, EventsGoToTheCurrentClientOnly) {
  auto clients = std::make_shared<AudioClients>([] {});
  auto older = std::make_shared<MockAudioEventHandlerRegistry>();
  auto newer = std::make_shared<MockAudioEventHandlerRegistry>();
  EXPECT_CALL(*older, dispatchEvent(::testing::_, ::testing::_, ::testing::_)).Times(0);
  EXPECT_CALL(*newer, dispatchEvent(AudioEvent::ROUTE_CHANGE, ::testing::_, ::testing::_))
      .WillOnce(::testing::Return(true));

  auto olderLease = clients->attach(older);
  auto newerLease = clients->attach(newer);

  EXPECT_TRUE(broadcast(*clients));
}

TEST(AudioClientsTest, ReleasingTheCurrentLeaseCleansUpAndDropsEvents) {
  int cleanups = 0;
  auto clients = std::make_shared<AudioClients>([&] { ++cleanups; });
  auto client = std::make_shared<MockAudioEventHandlerRegistry>();
  EXPECT_CALL(*client, dispatchEvent(::testing::_, ::testing::_, ::testing::_)).Times(0);

  auto lease = clients->attach(client);
  lease.reset();

  EXPECT_EQ(cleanups, 1);
  EXPECT_FALSE(broadcast(*clients));
}

TEST(AudioClientsTest, AttachingOverACurrentClientCleansUpBeforeTheNewOneGetsEvents) {
  int cleanups = 0;
  AudioClients *clientsInCleanup = nullptr;
  bool deliveredDuringCleanup = true;
  auto clients = std::make_shared<AudioClients>([&] {
    ++cleanups;
    deliveredDuringCleanup = broadcast(*clientsInCleanup);
  });
  clientsInCleanup = clients.get();
  auto older = std::make_shared<MockAudioEventHandlerRegistry>();
  auto newer = std::make_shared<MockAudioEventHandlerRegistry>();
  EXPECT_CALL(*older, dispatchEvent(::testing::_, ::testing::_, ::testing::_)).Times(0);
  EXPECT_CALL(*newer, dispatchEvent(::testing::_, ::testing::_, ::testing::_))
      .WillOnce(::testing::Return(true));

  auto olderLease = clients->attach(older);
  EXPECT_EQ(cleanups, 0);
  auto newerLease = clients->attach(newer);

  EXPECT_EQ(cleanups, 1);
  EXPECT_FALSE(deliveredDuringCleanup);
  EXPECT_TRUE(broadcast(*clients));
}

TEST(AudioClientsTest, ReleasingAnOlderLeaseAfterANewerAttachDoesNothing) {
  int cleanups = 0;
  auto clients = std::make_shared<AudioClients>([&] { ++cleanups; });
  auto older = std::make_shared<MockAudioEventHandlerRegistry>();
  auto newer = std::make_shared<MockAudioEventHandlerRegistry>();
  EXPECT_CALL(*newer, dispatchEvent(::testing::_, ::testing::_, ::testing::_))
      .WillOnce(::testing::Return(true));

  auto olderLease = clients->attach(older);
  auto newerLease = clients->attach(newer);
  olderLease.reset();

  EXPECT_EQ(cleanups, 1);
  EXPECT_TRUE(broadcast(*clients));

  newerLease.reset();
  EXPECT_EQ(cleanups, 2);
}

TEST(AudioClientsTest, AttachingAfterTheCurrentLeaseWasDroppedDoesNotCleanUpAgain) {
  int cleanups = 0;
  auto clients = std::make_shared<AudioClients>([&] { ++cleanups; });

  auto firstLease = clients->attach(std::make_shared<MockAudioEventHandlerRegistry>());
  firstLease.reset();
  auto secondLease = clients->attach(std::make_shared<MockAudioEventHandlerRegistry>());

  EXPECT_EQ(cleanups, 1);
}

TEST(AudioClientsTest, OnlyTheCurrentLeaseLocks) {
  auto clients = std::make_shared<AudioClients>([] {});

  auto olderLease = clients->attach(std::make_shared<MockAudioEventHandlerRegistry>());
  EXPECT_TRUE(olderLease->lockIfCurrent());
  auto newerLease = clients->attach(std::make_shared<MockAudioEventHandlerRegistry>());

  EXPECT_FALSE(olderLease->lockIfCurrent());
  EXPECT_TRUE(newerLease->lockIfCurrent());
}

TEST(AudioClientsTest, ReleasedLeaseDoesNotLockAndCleansUpOnce) {
  int cleanups = 0;
  auto clients = std::make_shared<AudioClients>([&] { ++cleanups; });

  auto lease = clients->attach(std::make_shared<MockAudioEventHandlerRegistry>());
  lease->release();

  EXPECT_FALSE(lease->lockIfCurrent());
  lease.reset();
  EXPECT_EQ(cleanups, 1);
}

TEST(AudioClientsTest, CleanupWaitsForTheLockToBeReleased) {
  std::atomic<bool> callFinished = false;
  std::atomic<bool> cleanedUpDuringCall = false;
  auto clients =
      std::make_shared<AudioClients>([&] { cleanedUpDuringCall = !callFinished.load(); });
  auto lease = clients->attach(std::make_shared<MockAudioEventHandlerRegistry>());

  std::promise<void> locked;
  std::thread caller([&] {
    const auto use = lease->lockIfCurrent();
    locked.set_value();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    callFinished = true;
  });
  locked.get_future().wait();
  lease->release();
  caller.join();

  EXPECT_FALSE(cleanedUpDuringCall);
}
