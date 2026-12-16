#pragma once

#include <audioapi/core/AudioNode.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/utils/Disposer.hpp>
#include <audioapi/decoding/SeekDecoderDaemon.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>
#include <audioapi/dsp/WsolaTimeStretcher.h>
#include <audioapi/types/NodeOptions.h>
#include <audioapi/utils/events/BufferingStateDispatcher.h>
#include <audioapi/utils/events/PositionChangedDispatcher.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace audioapi {

struct AudioFileSourceOptions;

inline constexpr auto ON_POSITION_CHANGED_INTERVAL = 0.25f;

/// @brief Debounce interval for BufferingStateDispatcher — see its header.
inline constexpr auto ON_BUFFERING_STATE_DEBOUNCE_INTERVAL = 0.15f;

/// @brief Decodes a file or in-memory buffer and plays it as a scheduled source.
class AudioFileSourceNode : public AudioScheduledSourceNode {
  friend class AudioFileSourceNodeTest;

 public:
  explicit AudioFileSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      AudioFileSourceOptions &options);

  /// @brief Signals the decoding daemon to wind down and clears playback state. The decoder is
  /// released by the render that finished the node (see releaseDecoder()).
  /// @note Audio thread only.
  void disable() override;

  /// @note Audio thread only.
  void advanceWithoutRender(const RenderQuantum &quantum) override;

  /// @brief Schedules playback, or resumes it when the source is paused.
  /// @note Audio thread only.
  void start(double when) override;

  /// @brief Sets linear gain applied when writing decoded samples.
  /// @note Audio thread only.
  void setVolume(float v) {
    volume_ = v;
  }

  /// @brief Sets time-stretched playback speed for decoded file sources.
  /// @note No-op for HLS live streams — playback rate changes are not supported.
  /// @note Audio thread only.
  void setPlaybackRate(float v);

  /// @brief True when the source is an FFmpeg HLS live/indefinite stream.
  [[nodiscard]] bool isHlsStreaming() const {
    return isHlsStreaming_;
  }

  /// @brief When true, playback speed changes preserve the original pitch.
  /// @note Audio thread only.
  void setPreservesPitch(bool v);

  /// @brief Stops decoding on the audio thread until playback is started again.
  /// @note Audio thread only.
  void pause() override;

  /// @brief Enables looping at end-of-file.
  /// @note Audio thread only.
  void setLoop(bool v) {
    if (seekDecoderDaemon_ != nullptr) {
      seekDecoderDaemon_->setLoop(v);
    }
  }

  /// @brief File duration in seconds (zero if unknown).
  double getDuration() const {
    return duration_;
  }

  /// @brief Current playback position in seconds.
  double getCurrentTime() const {
    return currentTime_.load(std::memory_order_acquire);
  }

  /// @brief Seeks asynchronously on a worker thread.
  /// @note Audio thread only.
  void seekToTime(double seconds);

  /// @brief Registers the JS callback for position-changed events. Pass 0 to unregister.
  /// @note JS thread only.
  void assignOnPositionChangedCallbackId(uint64_t callbackId);

  /// @brief Registers the JS callback for buffering-state-change events.
  /// Pass 0 to unregister.
  /// @note JS thread only.
  void assignOnBufferingStateChangeCallbackId(uint64_t callbackId);

  /// @brief True while the render thread has been unable to obtain a decoded
  /// frame for longer than @ref ON_BUFFERING_STATE_DEBOUNCE_INTERVAL. Not
  /// exposed to JS (event-driven there); kept for tests.
  [[nodiscard]] bool isBuffering() const {
    return bufferingStateDispatcher_.isBuffering();
  }

 protected:
  void processNode(const RenderQuantum &quantum) override;

 private:
  enum class FillMode : std::uint8_t { Passthrough, Resample, Wsola };

  /// Draining plays out the rate conversion's tail; StopPending stops on the next render.
  enum class EndOfStreamPhase : std::uint8_t { None, Draining, StopPending };

  /// @brief Frames the resampler carries between quanta, so interpolation and the fractional
  /// read position continue across quantum boundaries.
  static constexpr size_t RESAMPLE_HISTORY_FRAMES = 2;

  /// @brief Constructs the SeekDecoderDaemon and initialises metadata from the opened decoder.
  /// The daemon always exists afterwards; it is not open when the source could not be opened.
  /// @note JS Thread only
  void initDecoder(
      const std::shared_ptr<BaseAudioContext> &context,
      AudioFileSourceOptions &options);

  /// @brief Hands the decoder daemon to the graph's disposer once the node has finished. It owns
  /// the frame channel, FRAME_CHANNEL_CAPACITY chunks of decoded audio (about 4 MB), which would
  /// otherwise stay allocated until JS garbage-collects this node; the `<Audio>` tag replaces its
  /// file source after every end. `~SeekDecoderDaemon` joins the decoding thread, so the disposer's
  /// thread waits for the decoder's current read to return (a network read for a remote source).
  /// Keeps the daemon when the disposer's queue is full; call again in the next quantum.
  /// @note Audio thread only.
  void releaseDecoder(utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  /// @brief Renders one quantum; processNode() releases the decoder once this finished the node.
  /// @note Audio thread only.
  void render(const RenderQuantum &quantum);

  /// @brief Lets the daemon stop polling while nothing consumes frames: paused, or at rate 0.
  /// @note Audio thread only.
  void updateDecoderIdle();

  /// @brief Renders the quanta that need no decoded frames: the end-of-stream phases, the
  /// silence while a seek is pending, and silence once releaseDecoder() ran.
  /// @return true when this quantum is already rendered.
  /// @note Audio thread only.
  bool renderPreflight(int framesToProcess);

  /// @brief Picks the fill mode for the current rate and pitch setting; on a change, resets the
  /// stretcher it leaves and arms the transition ramp.
  /// @return The mode to render this quantum with.
  /// @note Audio thread only.
  FillMode updateFillMode();

  /// @brief Renders a quantum at playback rate 0: fades out and holds the playhead without taking
  /// decoded frames, so they play once the rate is nonzero again.
  /// @note Audio thread only.
  void renderHeldPlayhead();

  /// @brief Renders decoded frames unchanged, at playback rate 1 with the pitch preserved.
  /// @note Audio thread only.
  /// @return Number of source frames consumed from the decoder pipeline.
  size_t renderPassthrough(int framesToProcess);

  /// @brief Renders a speed-changed chunk while keeping pitch unchanged.
  /// @note Audio thread only.
  /// @return Number of source frames consumed from the decoder pipeline.
  size_t renderWithWsolaPitchPreservation(int framesToProcess);

  /// @brief Renders a speed-changed chunk with pitch following playback speed.
  /// @note Audio thread only.
  /// @return Number of source frames consumed from the decoder pipeline.
  size_t renderWithoutPitchPreservation(int framesToProcess);

  /// @brief Pulls @p framesNeeded decoded frames into @ref playbackRateBuffer_ starting at
  /// @p writeOffset, leaving frames before it untouched.
  /// @return Number of frames appended; fewer than requested when the decoder runs dry or the
  /// stream reaches a discontinuity or its end.
  /// @note Audio thread only.
  size_t accumulateStretchInput(size_t framesNeeded, size_t writeOffset = 0);

  /// @brief Moves the playback position to the discontinuous chunk at the head of the stream
  /// (a seek target or a loop restart) and makes its frames playable.
  /// @note Audio thread only.
  void continueFromDiscontinuity();

  /// @brief Clears WSOLA and resampler state, e.g. after a seek or a fill-mode change.
  /// @note Audio thread only.
  void resetRateConversion();

  /// @brief Renders one quantum of the end of the stream: the rate conversion's tail while it
  /// lasts, then a fade to silence.
  /// @note Audio thread only.
  void handleEndOfStreamPlayback(int framesToProcess);

  /// @brief Renders up to @p frames that the last fill mode still holds into @ref audioBuffer_.
  /// @return Number of frames rendered; zero once the tail has run out.
  /// @note Audio thread only.
  size_t drainRateConversion(size_t frames);

  /// @brief drainRateConversion() for the resampler, which keeps its last input frame in
  /// @ref resampleHistory_ until it has the next one to interpolate towards.
  /// @note Audio thread only.
  size_t drainResampler(size_t frames);

  /// @brief Ramps from the last emitted sample into @p buffer over its whole length, so a jump in
  /// the signal (fill-mode switch, end of stream) does not click.
  /// @note Audio thread only.
  void rampFromLastOutputFrame(DSPAudioBuffer &buffer);

  /// @brief Scales the rendered quantum after rate conversion, so a volume change is not held
  /// back by audio already buffered in the stretcher.
  /// @note Audio thread only.
  void applyVolume();

  /// @brief Remembers the last rendered sample per channel for @ref rampFromLastOutputFrame.
  /// @note Audio thread only.
  void captureLastOutputFrame();

  /// @brief Advances the playback position and sends the position-changed event when due.
  /// @param framesPlayed number of source frames played since the last call.
  /// @note Audio thread only.
  void advancePosition(int framesPlayed);

  float volume_;
  WsolaTimeStretcher wsolaStretcher_;
  /// @brief Planar stretch/resample input, sized once in initDecoder to the worst case.
  DSPAudioBuffer playbackRateBuffer_;

  std::array<std::array<float, RESAMPLE_HISTORY_FRAMES>, MAX_CHANNEL_COUNT> resampleHistory_{};
  /// @brief Read position of the next output frame, in frames of @ref playbackRateBuffer_ whose
  /// first RESAMPLE_HISTORY_FRAMES frames are @ref resampleHistory_.
  double resamplePosition_ = RESAMPLE_HISTORY_FRAMES;
  double duration_{0};
  double sampleRate_{0};
  /// @brief Copied from the daemon's stream info, so the JS thread can read it after
  /// releaseDecoder() released the daemon.
  bool isHlsStreaming_{false};
  std::atomic<double> currentTime_{0};

  float playbackRate_{1.0f};
  bool preservesPitch_{true};
  /// True before the first start and while paused.
  bool decoderPaused_{true};

  FillMode lastFillMode_{FillMode::Passthrough};
  std::array<float, MAX_CHANNEL_COUNT> lastOutputFrame_{};
  /// Set when the fill mode changes; the next render ramps in from @ref lastOutputFrame_.
  bool modeTransitionPending_{false};

  EndOfStreamPhase endOfStreamPhase_{EndOfStreamPhase::None};

  PositionChangedDispatcher positionChanged_;

  /// @brief Owns the buffering-state debounce/dispatch logic; see
  /// BufferingStateDispatcher.h for the policy.
  BufferingStateDispatcher bufferingStateDispatcher_;

  /// @brief Owns the decoding thread and hands out the frames it decodes.
  /// `~SeekDecoderDaemon` requests a stop and joins, so it must not run on the audio thread: releaseDecoder() hands it to
  /// the disposer, and otherwise it goes with this node, off the audio thread.
  /// Null once releaseDecoder() released it.
  std::unique_ptr<SeekDecoderDaemon> seekDecoderDaemon_;
};

} // namespace audioapi
