#include "NodeAudioPlayer.h"

#include <audioapi/core/utils/Constants.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <utility>

namespace audioapi {

NodeAudioPlayer::~NodeAudioPlayer() {
  // process.exit() finalizers must not leave orphan audio threads.
  cleanup();
}

bool NodeAudioPlayer::start() {
  beginOutputGeneration();
  if (!worker_.joinable()) {
    shouldStop_.store(false, std::memory_order_release);
    worker_ = std::thread(&NodeAudioPlayer::run, this);
  }
  return true;
}

void NodeAudioPlayer::cleanup() {
  shouldStop_.store(true, std::memory_order_release);
  if (worker_.joinable()) {
    worker_.join();
  }
}

bool NodeAudioPlayer::isRunning() const {
  return renderGate_->isArmed();
}

double NodeAudioPlayer::getOutputLatency() const {
  return 0.0;
}

double NodeAudioPlayer::getBaseLatency() const {
  return 0.0;
}

std::optional<OutputPresentation> NodeAudioPlayer::getOutputPresentation() {
  const auto anchor = latestOutputAnchor();
  if (!anchor) {
    return std::nullopt;
  }

  return OutputPresentation{
      .contextFrame = anchor->contextFrame, .presentationTimeNs = anchor->time.hostTimeNs};
}

bool NodeAudioPlayer::renderQuantum(std::chrono::steady_clock::time_point playsAt) {
  const auto pass = renderGate_->enter();
  if (!pass.isAdmitted()) {
    return false;
  }

  const auto playsAtNs =
      std::chrono::duration_cast<std::chrono::nanoseconds>(playsAt.time_since_epoch()).count();
  renderOutput(
      RENDER_QUANTUM_SIZE,
      OutputTime{.hostTimeNs = playsAtNs},
      [](const DSPAudioBuffer &, int, int, int) {});
  return true;
}

void NodeAudioPlayer::run() {
  const auto sampleRate = std::max(sampleRate_, 1.0f);
  const auto quantumDuration = std::chrono::microseconds(
      static_cast<int64_t>((static_cast<double>(RENDER_QUANTUM_SIZE) * 1'000'000.0) / sampleRate));

  // The virtual device's own clock: when the quantum about to be rendered leaves it. Paced by
  // absolute deadlines so a render's cost does not accumulate into the reported timestamps.
  auto nextQuantumAt = std::chrono::steady_clock::now();

  while (!shouldStop_.load(std::memory_order_acquire)) {
    if (!renderQuantum(nextQuantumAt)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      // Resume plays on from now, instead of racing to catch up on the silent time.
      nextQuantumAt = std::chrono::steady_clock::now();
      continue;
    }

    nextQuantumAt += quantumDuration;
    const auto now = std::chrono::steady_clock::now();
    if (nextQuantumAt <= now) {
      // The render did not keep up; a real device would have underrun here. Drop the backlog
      // rather than busy-rendering to catch up.
      nextQuantumAt = now;
      continue;
    }

    std::this_thread::sleep_until(nextQuantumAt);
  }
}

std::shared_ptr<AudioPlayer> createPlatformAudioPlayer(
    const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
    float sampleRate,
    const std::shared_ptr<AudioThreadGate> &renderGate,
    const std::shared_ptr<StreamFailureReporter> &streamFailures,
    AudioContextLatencyHint latencyHint,
    AndroidOutputProfile /*outputProfile*/) {
  return std::make_shared<NodeAudioPlayer>(
      renderAudio, sampleRate, renderGate, streamFailures, latencyHint);
}

} // namespace audioapi
