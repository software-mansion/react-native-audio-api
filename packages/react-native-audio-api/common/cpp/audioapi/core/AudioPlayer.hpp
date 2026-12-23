#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/types/AudioContextLatencyHint.h>
#include <audioapi/core/types/AudioContextOptions.h>
#include <audioapi/core/utils/AudioThreadGate.h>
#include <audioapi/core/utils/OutputTimestamp.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/Macros.h>
#include <audioapi/utils/concurrency/TripleBuffer.hpp>

#include <algorithm>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace audioapi {

/// @brief One platform output stream, driven by the `AudioContext` that owns it.
/// @note The context serializes `start`/`stop`/`cleanup`/`tryRecoverStream` under its driver mutex.
/// It also arms the render gate before a start and disarms it before a stop, which a player never
/// does.
class AudioPlayer {
 public:
  AudioPlayer(
      const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
      float sampleRate,
      std::shared_ptr<AudioThreadGate> renderGate,
      AudioContextLatencyHint latencyHint)
      : renderAudio_(renderAudio),
        renderBuffer_(
            std::make_unique<DSPAudioBuffer>(
                RENDER_QUANTUM_SIZE,
                DEFAULT_CHANNEL_COUNT,
                sampleRate)),
        sampleRate_(sampleRate),
        renderGate_(std::move(renderGate)),
        latencyHint_(latencyHint) {}
  DELETE_COPY_AND_MOVE(AudioPlayer);
  virtual ~AudioPlayer() = default;

  /// @brief Starts the stream, or continues a stopped one. Opens it first when there is none.
  /// @param onStreamFailure called when the stream dies, on any thread but the audio thread and
  /// with no player lock held. May be called after the player is gone, and may drop the player's
  /// last owner. Every call has to pass an equivalent one: a player may keep the first.
  virtual bool start(std::function<void()> onStreamFailure) = 0;
  /// @brief Stops the stream. May keep it open, so that `start()` is quick.
  virtual void stop() = 0;
  /// @brief Releases the stream and everything else `start()` acquired.
  virtual void cleanup() = 0;

  /// @brief Last chance to save a stream reported as failed. Returns false when it stays dead and
  /// the context has to stop. By default only checks whether the stream has come back by itself.
  /// @note Called with the context's driver mutex held, on the thread that reported the failure.
  virtual bool tryRecoverStream() {
    return isRunning();
  }

  [[nodiscard]] virtual double getBaseLatency() const = 0;
  [[nodiscard]] virtual double getOutputLatency() const = 0;

  /// Whether the stream is running and the render gate lets it render.
  [[nodiscard]] virtual bool isRunning() const = 0;

  /// @brief Which context frame leaves the output device when, or `std::nullopt` before the
  /// first rendered callback or on a platform that cannot tell.
  /// @note JS Thread only: it is the single reader of the anchors published from the audio thread.
  [[nodiscard]] virtual std::optional<OutputPresentation> getOutputPresentation() = 0;

  /// @brief Now on the clock `getOutputPresentation()` reports its times in. It has to be the
  /// clock this platform's JS runtime reads for `performance.now()`: the timestamp is only
  /// useful for turning one of those readings into a context time.
  [[nodiscard]] virtual std::int64_t presentationClockNowNs() const {
    return steadyClockNowNs();
  }

 protected:
  /// When, and where in the device stream, a render callback's first output sample plays.
  struct OutputTime {
    /// Time the platform attached to that sample, before output latency, on the clock
    /// `presentationClockNowNs()` reads.
    std::int64_t hostTimeNs = 0;
    /// Index of that sample in the device stream, counted by platform.
    std::int64_t streamFrame = 0;
  };

  /// A render callback's first output sample, tied to the platform's own timeline.
  struct OutputAnchor {
    /// Context frame of that sample.
    std::int64_t contextFrame = 0;
    OutputTime time;
    /// The output generation the anchor was published in.
    std::uint64_t generation = 0;
    bool isValid = false;
  };

  /// @brief Renders @p numFrames of device output. The graph is always pulled in whole quanta:
  /// what the device has no room for stays in `renderBuffer_` and plays first in the next call.
  /// That holds across a stop too: the graph stands still meanwhile, so those are the next frames
  /// due.
  /// @param time published as the output anchor; `std::nullopt` when the platform cannot tell.
  /// @param write copies a run of frames to the device, called as
  /// `write(const DSPAudioBuffer &source, int sourceStart, int outputStart, int frames)`.
  /// @note Audio Thread only, within an admitted pass of `renderGate_`.
  template <std::invocable<const DSPAudioBuffer &, int, int, int> WriteFrames>
  void
  renderOutput(int numFrames, const std::optional<OutputTime> &time, const WriteFrames &write) {
    if (time) {
      publishOutputAnchor(
          {.contextFrame = renderedFrames_ - unplayedFrames_,
           .time = *time,
           .generation = outputGeneration_.load(std::memory_order_acquire),
           .isValid = true});
    }

    int outputStart = 0;
    while (outputStart < numFrames) {
      if (unplayedFrames_ == 0) {
        renderAudio_(renderBuffer_.get(), RENDER_QUANTUM_SIZE);
        // Limited here, not in the destination node, so offline renders stay spec-accurate.
        renderBuffer_->normalize();
        renderedFrames_ += RENDER_QUANTUM_SIZE;
        unplayedFrames_ = RENDER_QUANTUM_SIZE;
      }

      const int frames = std::min(numFrames - outputStart, unplayedFrames_);
      write(*renderBuffer_, RENDER_QUANTUM_SIZE - unplayedFrames_, outputStart, frames);
      unplayedFrames_ -= frames;
      outputStart += frames;
    }
  }

  /// @brief Call before every stream start. Anchors published before it become stale:
  /// extrapolating one would span the pause, and after a rebuild its positions belong to a stream
  /// the new one does not continue.
  void beginOutputGeneration() {
    outputGeneration_.fetch_add(1, std::memory_order_release);
  }

  /// @note JS Thread only. `std::nullopt` until the current start publishes an anchor.
  [[nodiscard]] std::optional<OutputAnchor> latestOutputAnchor() {
    const OutputAnchor anchor = *outputAnchors_.getForReader();
    if (!anchor.isValid || anchor.generation != outputGeneration_.load(std::memory_order_acquire)) {
      return std::nullopt;
    }
    return anchor;
  }

  std::function<void(DSPAudioBuffer *, int)> renderAudio_;
  std::unique_ptr<DSPAudioBuffer> renderBuffer_;
  float sampleRate_;
  /// The context's gate. A render callback takes a pass before it touches the player, so the
  /// context can wait out every render after a stop. Shared so a platform callback that outlives
  /// the player can still enter it: by then the context has disarmed it for good.
  const std::shared_ptr<AudioThreadGate> renderGate_;
  AudioContextLatencyHint latencyHint_;

 private:
  /// @note Audio Thread only.
  void publishOutputAnchor(const OutputAnchor &anchor) {
    *outputAnchors_.getForWriter() = anchor;
    outputAnchors_.publish();
  }

  /// Frames pulled from the graph so far. The realtime context renders only through this player,
  /// and `processGraph` advances its frame counter by exactly these frames, so this equals the
  /// context frame of the next frame to render. Audio Thread only.
  std::int64_t renderedFrames_ = 0;
  /// Frames at the end of `renderBuffer_` the device has not taken yet. Audio Thread only.
  int unplayedFrames_ = 0;
  TripleBuffer<OutputAnchor> outputAnchors_;
  /// Counts stream starts, to tell anchors of the current one from older ones.
  std::atomic<std::uint64_t> outputGeneration_{0};
};

/// Builds the platform's AudioPlayer.
std::shared_ptr<AudioPlayer> createPlatformAudioPlayer(
    const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
    float sampleRate,
    const std::shared_ptr<AudioThreadGate> &renderGate,
    AudioContextLatencyHint latencyHint,
    AndroidOutputProfile outputProfile);

} // namespace audioapi
