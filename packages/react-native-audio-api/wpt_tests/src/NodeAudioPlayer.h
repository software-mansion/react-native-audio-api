#pragma once

#include <audioapi/core/AudioPlayer.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>

namespace audioapi {

class NodeAudioPlayer final : public AudioPlayer {
 public:
  NodeAudioPlayer(
      const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
      float sampleRate,
      const std::shared_ptr<AudioThreadGate> &renderGate,
      const std::shared_ptr<StreamFailureReporter> &streamFailures,
      AudioContextLatencyHint latencyHint)
      : AudioPlayer(renderAudio, sampleRate, renderGate, streamFailures, latencyHint) {}
  ~NodeAudioPlayer() override;

  DELETE_COPY_AND_MOVE(NodeAudioPlayer);

  bool start() override;
  /// Nothing to do: the worker idles while the render gate is disarmed.
  void stop() override {}
  void cleanup() override;

  [[nodiscard]] bool isRunning() const override;
  [[nodiscard]] double getOutputLatency() const override;
  [[nodiscard]] double getBaseLatency() const override;

  /// The virtual device plays a quantum at the deadline the render loop paced it to, with no
  /// output latency between the two.
  [[nodiscard]] std::optional<OutputPresentation> getOutputPresentation() override;

 private:
  void run();
  /// Renders the quantum that plays at @p playsAt, or returns false when the gate is disarmed.
  bool renderQuantum(std::chrono::steady_clock::time_point playsAt);

  std::atomic<bool> shouldStop_{false};
  std::thread worker_;
};

} // namespace audioapi
