#include <audioapi/core/utils/AudioThreadGate.h>
#include <gtest/gtest.h>
#include <atomic>
#include <thread>

namespace audioapi {

// NOLINTBEGIN

// A player stops by disarming its gate and waiting, then frees what its render callbacks use. No
// admitted callback may still run once the wait returns, however the two threads interleave. Run
// under --tsan: `stateCallbacksTouch` is a plain int, so any overlap is reported as a data race.
TEST(AudioThreadGateTest, NoAdmittedPassOutlivesDisarmAndWait) {
  constexpr int kStops = 20000;
  AudioThreadGate gate;
  int stateCallbacksTouch = 0;
  std::atomic<bool> admittedPassAlive{false};
  std::atomic<bool> running{true};

  std::thread callbacks([&] {
    while (running.load(std::memory_order_relaxed)) {
      auto pass = gate.enter();
      if (pass.isAdmitted()) {
        admittedPassAlive.store(true, std::memory_order_relaxed);
        ++stateCallbacksTouch;
        admittedPassAlive.store(false, std::memory_order_relaxed);
      }
    }
  });

  int overlaps = 0;
  for (int stop = 0; stop < kStops; ++stop) {
    gate.arm();
    std::this_thread::yield();
    gate.disarmAndWait();
    if (admittedPassAlive.load(std::memory_order_relaxed)) {
      ++overlaps;
    }
    stateCallbacksTouch = 0;
  }

  running.store(false, std::memory_order_relaxed);
  callbacks.join();
  EXPECT_EQ(overlaps, 0);
}

// A callback that enters while the gate is disarmed must not be admitted, so a player that has
// stopped for good never renders again.
TEST(AudioThreadGateTest, DisarmedGateAdmitsNoPass) {
  AudioThreadGate gate;
  EXPECT_FALSE(gate.enter().isAdmitted());

  gate.arm();
  EXPECT_TRUE(gate.enter().isAdmitted());

  gate.disarmAndWait();
  EXPECT_FALSE(gate.enter().isAdmitted());
}

// NOLINTEND

} // namespace audioapi
