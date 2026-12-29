#pragma once

#include <audioapi/core/AudioNode.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/sources/BufferingStateDispatcher.h>
#include <audioapi/core/sources/PositionChangedDispatcher.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/decoding/DecodedFrameReader.h>
#include <audioapi/decoding/DecodingDaemon.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>
#include <audioapi/dsp/Declicker.h>
#include <audioapi/dsp/TimeStretcher.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace audioapi {

struct StreamSourceOptions;

/// In seconds.
inline constexpr auto ON_POSITION_CHANGED_INTERVAL = 0.25f;

/// In seconds. See BufferingStateDispatcher.
inline constexpr auto ON_BUFFERING_STATE_DEBOUNCE_INTERVAL = 0.1f;

/// @brief Decodes a file or in-memory buffer and plays it as a scheduled source.
class StreamSourceNode : public AudioScheduledSourceNode {
  friend class StreamSourceNodeTest;

 public:
  explicit StreamSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      StreamSourceOptions &options);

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

  /// Ignores rates outside [0, dsp::Wsola::MAX_PLAYBACK_RATE]. 0 holds the playhead.
  /// Ignores every rate on a live source, which always plays at 1.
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

  /// Asynchronous: renders silence until the decoding thread has performed the seek. A time outside
  /// the file goes to its nearest end.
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

  /// @note JS thread only.
  void initDecoder(const std::shared_ptr<BaseAudioContext> &context, StreamSourceOptions &options);

  /// Hands the daemon to the disposer once the node has finished: its frame channel holds about 4 MB
  /// that would otherwise stay until JS garbage-collects the node. Does nothing when the disposer is
  /// full, so call it again in the next quantum.
  void releaseDecoder(Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  void updateDecoderIdle();

  /// For gaps in playback: fades out, and back in once there is audio again.
  void renderSilence();

  void continueFromSeek(decoding::DecodedFrameReader &reader);

  /// Renders @p frames to @p startOffset. The last frame of the stream schedules the stop.
  void renderFrames(decoding::DecodedFrameReader &reader, size_t startOffset, size_t frames);

  /// Applies the volume after stretching, so a change is not delayed by buffered audio, then a
  /// pending transition ramp.
  void finishQuantum();

  /// @param framesPlayed source frames, not output frames.
  void updatePosition(double position, int framesPlayed);

  float volume_;
  dsp::TimeStretcher stretcher_;
  dsp::Declicker declicker_;

  double duration_{0};
  double sampleRate_{0};
  /// Copied from the daemon: JS reads it after releaseDecoder().
  bool isLive_{false};
  std::atomic<double> currentTime_{0};

  float playbackRate_{1.0f};
  bool preservesPitch_{true};

  PositionChangedDispatcher positionChanged_;

  BufferingStateDispatcher bufferingStateDispatcher_;

  /// Null once released. Its destructor joins the decoding thread, so it must never run on the audio
  /// thread.
  std::unique_ptr<decoding::DecodingDaemon> decodingDaemon_;
};

} // namespace audioapi
