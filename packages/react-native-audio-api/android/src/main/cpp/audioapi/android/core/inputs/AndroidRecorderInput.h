#pragma once

#include <audioapi/android/utils/AndroidLogTag.h>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/inputs/AudioRecorderOptions.h>
#include <audioapi/core/inputs/IRecorderInput.h>
#include <audioapi/utils/Macros.h>
#include <oboe/Oboe.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace audioapi {

class RecorderInputGate;

/// @brief An Oboe input stream on the device AudioInputRouter selects, as the recorder's capture
/// stream.
class AndroidRecorderInput final : public IRecorderInput,
                                   public oboe::AudioStreamCallback,
                                   public oboe::AudioStreamRoutingCallback,
                                   public std::enable_shared_from_this<AndroidRecorderInput> {
 public:
  explicit AndroidRecorderInput(const AudioRecorderOptions &options);
  ~AndroidRecorderInput() override;
  DELETE_COPY_AND_MOVE(AndroidRecorderInput);

  /// Asks AudioInputRouter which device to capture from, which can wait seconds for a Bluetooth
  /// headset's SCO link.
  RouteLease acquireRoute() noexcept override;
  Result<NoneType, std::string> open(
      RouteLease route,
      InputOpenPurpose purpose,
      std::shared_ptr<RecorderInputGate> gate,
      RecorderInputEvents events) override;
  Result<NoneType, std::string> start() override;
  void pause() override;
  Result<NoneType, std::string> resume() override;
  void close() override;

  [[nodiscard]] Result<StreamFormat, std::string> getCurrentFormat() const override;
  [[nodiscard]] bool isRunning() const override;
  [[nodiscard]] double latency(double callbackSeconds) const override;

  /// Audio thread. Oboe delivers interleaved float32 and the recorder takes planar, so each
  /// buffer is repacked here once.
  oboe::DataCallbackResult
  onAudioReady(oboe::AudioStream *stream, void *audioData, int32_t numFrames) override;

  /// Oboe's error thread. A disconnected stream is reported as RecorderInputEvents::lost(), which
  /// reopens it; any other error pauses capture until resume() opens a new stream.
  void onErrorAfterClose(oboe::AudioStream *stream, oboe::Result error) override;

  /// Oboe's helper thread, when the platform moves the stream to another device instead of
  /// disconnecting it (Android 17+).
  void onRoutingChanged(oboe::AudioStream *stream, const int32_t *deviceIds, int32_t numDevices)
      override;

 private:
  static constexpr const char *LOG_TAG = RN_AUDIO_API_LOG_TAG("AndroidRecorderInput");

  /// Opens a validated stream on @p deviceId and takes its format. Control thread, with the gate
  /// disarmed: it reallocates what the data callback reads.
  Result<std::shared_ptr<oboe::AudioStream>, std::string> openStream(int32_t deviceId);
  /// Tells the router which device stream_ captures from.
  void reportCaptureDevice();

  const AudioRecorderOptions::AndroidInputPreset inputPreset_;

  /// Held from open() to close(). Control thread.
  RouteLease route_;
  /// The open stream's format. Control thread.
  StreamFormat format_{};

  /// Set in open(), before the stream starts, and read by the data callback.
  std::shared_ptr<RecorderInputGate> gate_;
  AudioBuffer planarInput_;
  int channelCount_ = 0;

  /// Written on the control thread only, which reads stream_ without it. Guards stream_ for the
  /// getters and the error thread, which read it off the control thread, and keeps them from
  /// querying a stream that close() is tearing down.
  mutable std::mutex streamMutex_;
  std::shared_ptr<oboe::AudioStream> stream_;
  /// Held across reading the device and reporting it, so a report never overtakes a newer one or
  /// close(). Taken before streamMutex_.
  std::mutex deviceReportMutex_;
  /// Those of the open() that opened stream_; guarded by streamMutex_ with it.
  std::optional<RecorderInputEvents> events_;
  /// The last session that reported a capture outranking its preset, or 0. Keyed by session
  /// because a start whose route went stale opens as InputOpenPurpose::ContinueSession. Guarded by
  /// streamMutex_, so a claim and the check that its stream is still stream_ are one step.
  uint64_t outrankingReportedSession_ = 0;

  /// Whether capture is started: set by start() and resume(), cleared by pause(), close() and a
  /// stream error that is not a lost device.
  /// Not read from the stream, whose own state trails the request to start it.
  std::atomic<bool> isStarted_{false};
};

} // namespace audioapi
