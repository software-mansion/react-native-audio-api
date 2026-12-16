#pragma once

#include <audioapi/core/AudioNode.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/utils/Disposer.hpp>
#include <audioapi/decoding/DecodedFrameReader.h>
#include <audioapi/decoding/DecodingDaemon.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>
#include <audioapi/dsp/LinearStretcher.h>
#include <audioapi/dsp/WsolaStretcher.h>
#include <audioapi/types/NodeOptions.h>
#include <audioapi/utils/events/BufferingStateDispatcher.h>
#include <audioapi/utils/events/PositionChangedDispatcher.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace audioapi {

struct AudioFileSourceOptions;

/// In seconds.
inline constexpr auto ON_POSITION_CHANGED_INTERVAL = 0.25f;

/// In seconds. See BufferingStateDispatcher.
inline constexpr auto ON_BUFFERING_STATE_DEBOUNCE_INTERVAL = 0.1f;

/// @brief Decodes a file or in-memory buffer and plays it as a scheduled source.
class StreamingSourceNode : public AudioScheduledSourceNode {
  friend class StreamingSourceNodeTest;

 public:
  explicit StreamingSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      AudioFileSourceOptions &options);

  /// The decoder itself is released later, see releaseDecoder().
  /// @note Audio thread only.
  void disable() override;

  /// @note Audio thread only.
  void advanceWithoutRender(const RenderQuantum &quantum) override;

  /// Also resumes a paused source.
  /// @note Audio thread only.
  void start(double when) override;

  /// @note Audio thread only.
  void setVolume(float v) {
    volume_ = v;
  }

  /// Ignores rates outside [0, WsolaStretcher::MAX_PLAYBACK_RATE]. 0 holds the playhead.
  /// @note Audio thread only.
  void setPlaybackRate(float v);

  [[nodiscard]] bool isLive() const {
    return isLive_;
  }

  /// @note Audio thread only.
  void setPreservesPitch(bool v) {
    preservesPitch_ = v;
  }

  /// @note Audio thread only.
  void pause() override;

  /// @note Audio thread only.
  void setLoop(bool v) {
    if (decodingDaemon_ != nullptr) {
      decodingDaemon_->setLoop(v);
    }
  }

  /// In seconds; 0 if unknown.
  double getDuration() const {
    return duration_;
  }

  /// In seconds.
  double getCurrentTime() const {
    return currentTime_.load(std::memory_order_acquire);
  }

  /// Asynchronous: renders silence until the decoding thread has performed the seek.
  /// @note Audio thread only.
  void seekToTime(double seconds);

  /// Pass 0 to unregister.
  /// @note JS thread only.
  void assignOnPositionChangedCallbackId(uint64_t callbackId);

  /// Pass 0 to unregister.
  /// @note JS thread only.
  void assignOnBufferingStateChangeCallbackId(uint64_t callbackId);

  /// For tests; JS gets events instead.
  [[nodiscard]] bool isBuffering() const {
    return bufferingStateDispatcher_.isBuffering();
  }

 protected:
  void processNode(const RenderQuantum &quantum) override;

 private:
  // Audio thread only, unless noted otherwise.

  //
  enum class RateConversionMode : std::uint8_t { Passthrough, Resample, Wsola };

  /// Draining plays out the rate conversion's tail; StopPending stops on the next render.
  enum class EndOfStreamPhase : std::uint8_t { None, Draining, StopPending };

  /// @note JS thread only.
  void initDecoder(
      const std::shared_ptr<BaseAudioContext> &context,
      AudioFileSourceOptions &options);

  /// Hands the daemon to the disposer once the node has finished: its frame channel holds about 4 MB
  /// that would otherwise stay until JS garbage-collects the node. Does nothing when the disposer is
  /// full, so call it again in the next quantum.
  void releaseDecoder(utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  void render(const RenderQuantum &quantum);

  void updateDecoderIdle();

  /// Renders the quanta that need no decoded frames: end of stream, a pending seek, no decoder.
  /// @return The reader for this quantum, or @c nullptr when it is already rendered.
  [[nodiscard]] DecodedFrameReader *renderPreflight(int framesToProcess);

  /// On a change, resets the rate conversion and arms the transition ramp.
  RateConversionMode updateRateConversionMode();

  /// Playback rate 0: fades out and takes no frames, so they play once the rate is nonzero.
  void renderHeldPlayhead();

  /// The three rate conversion modes. Each returns the number of source frames played.
  size_t renderPassthrough(DecodedFrameReader &reader, int framesToProcess);
  size_t renderWithWsolaPitchPreservation(DecodedFrameReader &reader, int framesToProcess);
  size_t renderWithoutPitchPreservation(DecodedFrameReader &reader, int framesToProcess);

  void continueFromSeek(DecodedFrameReader &reader);

  void resetRateConversion();

  /// Renders the rate conversion's tail while it lasts, then a fade to silence.
  void handleEndOfStreamPlayback(int framesToProcess);

  /// @return Frames rendered; 0 once the tail has run out.
  size_t drainRateConversion(size_t frames);

  /// Hides a jump in the signal by ramping from the last emitted sample over the whole quantum.
  void rampFromLastOutputFrame();

  /// Applies the volume after rate conversion, so a change is not delayed by buffered audio, then a
  /// pending transition ramp.
  void finishQuantum();

  void fadeOutQuantum();

  void captureLastOutputFrame();

  /// Also arms @ref framesUntilLoopStart_ when the read runs through a loop restart.
  /// @return Frames read; fewer than requested at a seek, at the end or when the decoder runs dry.
  size_t readFrames(
      DecodedFrameReader &reader,
      DSPAudioBuffer &destination,
      size_t destinationOffset,
      size_t frameCount);

  /// @param framesPlayed source frames, not output frames.
  void advancePosition(int framesPlayed);

  float volume_;
  WsolaStretcher wsolaStretcher_;
  LinearStretcher linearStretcher_;
  /// Input of the rate conversion, sized for the worst case in initDecoder().
  DSPAudioBuffer playbackRateBuffer_;

  double duration_{0};
  double sampleRate_{0};
  /// Copied from the daemon: JS reads it after releaseDecoder().
  bool isLive_{false};
  std::atomic<double> currentTime_{0};
  /// Source frames read but not yet played: the WSOLA stretcher's warm-up.
  size_t framesReadAhead_{0};
  /// Set once a loop restart is read: the position wraps only when the restart is heard.
  std::optional<size_t> framesUntilLoopStart_;

  float playbackRate_{1.0f};
  bool preservesPitch_{true};

  RateConversionMode lastRateConversionMode_{RateConversionMode::Passthrough};
  std::array<float, MAX_CHANNEL_COUNT> lastOutputFrame_{};
  /// The next render ramps in from @ref lastOutputFrame_.
  bool modeTransitionPending_{false};

  EndOfStreamPhase endOfStreamPhase_{EndOfStreamPhase::None};

  PositionChangedDispatcher positionChanged_;

  BufferingStateDispatcher bufferingStateDispatcher_;

  /// Null once released. Its destructor joins the decoding thread, so it must never run on the audio
  /// thread.
  std::unique_ptr<DecodingDaemon> decodingDaemon_;
};

} // namespace audioapi
