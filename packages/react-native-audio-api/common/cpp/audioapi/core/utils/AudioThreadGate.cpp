#include <audioapi/core/utils/AudioThreadGate.h>

#include <thread>

namespace audioapi {

// Increment before reading armed_, so a wait can never miss this pass.
AudioThreadPass::AudioThreadPass(AudioThreadGate &gate) : gate_(gate) {
  gate.callbacksInFlight_.fetch_add(1, std::memory_order_seq_cst);
  // NOLINTNEXTLINE(cppcoreguidelines-prefer-member-initializer)
  isAdmitted_ = gate.armed_.load(std::memory_order_seq_cst);
}

AudioThreadPass::~AudioThreadPass() {
  gate_.callbacksInFlight_.fetch_sub(1, std::memory_order_release);
}

void AudioThreadGate::arm() {
  armed_.store(true, std::memory_order_seq_cst);
}

void AudioThreadGate::disarm() {
  armed_.store(false, std::memory_order_seq_cst);
}

void AudioThreadGate::waitForQuiescence() const {
  while (callbacksInFlight_.load(std::memory_order_seq_cst) != 0) {
    std::this_thread::yield();
  }
}

void AudioThreadGate::disarmAndWait() {
  disarm();
  waitForQuiescence();
}

} // namespace audioapi
