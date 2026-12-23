#include <android/log.h>
#include <audioapi/android/core/inputs/AndroidRecorderInput.h>
#include <audioapi/android/system/NativeInputRouting.h>
#include <audioapi/android/utils/OboeStreamErrors.h>

#include <audioapi/core/inputs/RecorderInputGate.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/UnitConversion.h>

#include <array>
#include <cassert>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace audioapi {

namespace {

/// Oboe's preset for each option. PlatformDefault sets none, which keeps Oboe's own default.
std::optional<oboe::InputPreset> toOboeInputPreset(
    AudioRecorderOptions::AndroidInputPreset preset) {
  using AndroidInputPreset = AudioRecorderOptions::AndroidInputPreset;
  switch (preset) {
    case AndroidInputPreset::PlatformDefault:
      return std::nullopt;
    case AndroidInputPreset::Generic:
      return oboe::InputPreset::Generic;
    case AndroidInputPreset::Camcorder:
      return oboe::InputPreset::Camcorder;
    case AndroidInputPreset::VoiceRecognition:
      return oboe::InputPreset::VoiceRecognition;
    case AndroidInputPreset::VoiceCommunication:
      return oboe::InputPreset::VoiceCommunication;
    case AndroidInputPreset::Unprocessed:
      return oboe::InputPreset::Unprocessed;
    case AndroidInputPreset::VoicePerformance:
      return oboe::InputPreset::VoicePerformance;
  }
  return std::nullopt;
}

} // namespace

AndroidRecorderInput::AndroidRecorderInput(const AudioRecorderOptions &options)
    : inputPreset_(options.androidInputPreset) {}

AndroidRecorderInput::~AndroidRecorderInput() {
  close();
}

RouteLease AndroidRecorderInput::acquireRoute() noexcept {
  try {
    RouteLease route(
        new std::optional<int32_t>(), RouteReleaser{&NativeInputRouting::releaseInputRoute});
    *route = NativeInputRouting::acquireInputRoute();
    return route;
  } catch (const std::exception &exception) {
    __android_log_print(
        ANDROID_LOG_ERROR, LOG_TAG, "Could not acquire the input route: %s", exception.what());
    return {};
  }
}

Result<NoneType, std::string> AndroidRecorderInput::open(
    RouteLease route,
    InputOpenPurpose purpose,
    std::shared_ptr<RecorderInputGate> gate,
    RecorderInputEvents events) {
  const auto routedDevice = route != nullptr ? *route : std::nullopt;
  if (!routedDevice.has_value()) {
    if (purpose == InputOpenPurpose::StartSession) {
      return Err("The selected Bluetooth microphone could not be connected.");
    }
    __android_log_print(
        ANDROID_LOG_WARN,
        LOG_TAG,
        "The selected input could not be routed, continuing on the default input");
  }

  auto streamResult = openStream(routedDevice.value_or(NativeInputRouting::kSystemDefaultDeviceId));
  if (streamResult.is_err()) {
    return Err(streamResult.unwrap_err());
  }

  assert(gate_ == nullptr || gate_ == gate);
  if (gate_ == nullptr) {
    gate_ = std::move(gate);
  }

  {
    std::scoped_lock streamLock(streamMutex_);
    stream_ = std::move(streamResult).unwrap();
    events_ = std::move(events);
  }
  reportCaptureDevice();
  route_ = std::move(route);

  return Ok(None);
}

Result<std::shared_ptr<oboe::AudioStream>, std::string> AndroidRecorderInput::openStream(
    int32_t deviceId) {
  oboe::AudioStreamBuilder builder;
  builder.setSharingMode(oboe::SharingMode::Exclusive)
      ->setDirection(oboe::Direction::Input)
      ->setFormat(oboe::AudioFormat::Float)
      ->setFormatConversionAllowed(true)
      ->setPerformanceMode(oboe::PerformanceMode::None)
      ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)
      ->setDataCallback(shared_from_this())
      ->setErrorCallback(shared_from_this())
      ->setRoutingCallback(shared_from_this());

  if (auto preset = toOboeInputPreset(inputPreset_)) {
    builder.setInputPreset(*preset);
  }

  if (deviceId != NativeInputRouting::kSystemDefaultDeviceId) {
    builder.setDeviceId(deviceId);
  }

  std::shared_ptr<oboe::AudioStream> stream;
  auto result = builder.openStream(stream);

  if (result != oboe::Result::OK || stream == nullptr) {
    return Err("Failed to open audio stream: " + std::string(oboe::convertToText(result)));
  }
  if (stream->getSampleRate() <= 0 || stream->getChannelCount() <= 0 ||
      stream->getBufferSizeInFrames() <= 0) {
    stream->close();
    return Err("Audio stream is not initialized.");
  }
  if (stream->getChannelCount() > MAX_CHANNEL_COUNT) {
    stream->close();
    return Err("Input channel count exceeds MAX_CHANNEL_COUNT");
  }

  // The selection is a preference, as on iOS: when the platform routes elsewhere (the device is
  // gone, or OpenSL ES, which ignores setDeviceId and reports kUnspecified), recording continues
  // on the routed device instead of failing.
  if (deviceId != NativeInputRouting::kSystemDefaultDeviceId && stream->getDeviceId() != deviceId) {
    __android_log_print(
        ANDROID_LOG_WARN,
        LOG_TAG,
        "Input device %d was requested, but the capture stream opened on device %d",
        deviceId,
        stream->getDeviceId());
  }

  const auto sampleRate = static_cast<float>(stream->getSampleRate());
  channelCount_ = stream->getChannelCount();
  format_ = StreamFormat{
      .layout = {.sampleRate = sampleRate, .channelCount = channelCount_},
      .maxFramesPerBuffer = static_cast<size_t>(stream->getBufferSizeInFrames())};
  planarInput_ = AudioBuffer(format_.maxFramesPerBuffer, channelCount_, sampleRate);

  return Ok(std::move(stream));
}

Result<NoneType, std::string> AndroidRecorderInput::start() {
  if (stream_ == nullptr) {
    return Err("Audio stream is not open");
  }

  auto result = stream_->requestStart();
  if (result != oboe::Result::OK) {
    return Err("Failed to start stream: " + std::string(oboe::convertToText(result)));
  }

  isStarted_.store(true, std::memory_order_release);
  return Ok(None);
}

/// Stops the stream and keeps it open for resume(). AAudio cannot pause an input stream, so a
/// stopped one is what lets the microphone go idle.
void AndroidRecorderInput::pause() {
  isStarted_.store(false, std::memory_order_release);

  if (stream_ != nullptr) {
    stream_->stop();
  }
}

Result<NoneType, std::string> AndroidRecorderInput::resume() {
  if (stream_ == nullptr) {
    return Err("Audio stream is not open");
  }

  // Closed by Oboe for an error that left the session paused (see onErrorAfterClose()). The new
  // stream opens on the route this input still holds, while the recorder delivers no frames.
  if (stream_->getState() == oboe::StreamState::Closed) {
    const auto routedDevice = route_ != nullptr ? *route_ : std::nullopt;
    auto streamResult =
        openStream(routedDevice.value_or(NativeInputRouting::kSystemDefaultDeviceId));
    if (streamResult.is_err()) {
      return Err(streamResult.unwrap_err());
    }
    {
      std::scoped_lock streamLock(streamMutex_);
      stream_ = std::move(streamResult).unwrap();
    }
    reportCaptureDevice();
  }

  auto result = stream_->start();
  if (result != oboe::Result::OK) {
    return Err("Failed to resume stream: " + std::string(oboe::convertToText(result)));
  }

  isStarted_.store(true, std::memory_order_release);
  return Ok(None);
}

void AndroidRecorderInput::close() {
  isStarted_.store(false, std::memory_order_release);
  // Through the route release, which clears the reported device.
  std::scoped_lock reportLock(deviceReportMutex_);

  {
    std::scoped_lock streamLock(streamMutex_);
    if (stream_ != nullptr) {
      stream_->requestStop();
      stream_->close();
      stream_.reset();
    }
  }

  route_ = nullptr;
}

Result<StreamFormat, std::string> AndroidRecorderInput::getCurrentFormat() const {
  if (stream_ == nullptr) {
    return Err("audio stream is not open");
  }
  return Ok(format_);
}

bool AndroidRecorderInput::isRunning() const {
  return isStarted_.load(std::memory_order_acquire);
}

double AndroidRecorderInput::latency(double callbackSeconds) const {
  std::scoped_lock streamLock(streamMutex_);

  if (stream_ == nullptr) {
    return 0.0;
  }

  const auto latencyResult = stream_->calculateLatencyMillis();
  if (latencyResult && latencyResult.value() > 0.0) {
    return millisecondsToSeconds(latencyResult.value());
  }

  if (callbackSeconds > 0.0) {
    return callbackSeconds;
  }

  const int32_t framesPerBurst = stream_->getFramesPerBurst();
  const int32_t sampleRate = stream_->getSampleRate();
  if (framesPerBurst > 0 && sampleRate > 0) {
    return static_cast<double>(framesPerBurst) / static_cast<double>(sampleRate);
  }

  return 0.0;
}

oboe::DataCallbackResult AndroidRecorderInput::onAudioReady(
    oboe::AudioStream * /*stream*/,
    void *audioData,
    int32_t numFrames) {
  const auto pass = gate_->enter();
  const auto frames = static_cast<size_t>(numFrames);
  if (!pass.isAdmitted() || audioData == nullptr || numFrames <= 0 ||
      frames > planarInput_.getSize()) {
    return oboe::DataCallbackResult::Continue;
  }

  planarInput_.deinterleaveFrom(static_cast<const float *>(audioData), frames);

  std::array<const float *, MAX_CHANNEL_COUNT> channels{};
  for (int channel = 0; channel < channelCount_; ++channel) {
    channels[channel] = planarInput_.getChannel(channel)->begin();
  }
  gate_->deliver(pass, channels.data(), channelCount_, numFrames);

  return oboe::DataCallbackResult::Continue;
}

void AndroidRecorderInput::onErrorAfterClose(oboe::AudioStream *stream, oboe::Result error) {
  std::optional<RecorderInputEvents> events;
  bool outrankingReported = false;
  {
    std::scoped_lock streamLock(streamMutex_);
    // Reported late, for a stream that was already closed or replaced.
    if (stream_.get() != stream) {
      return;
    }
    events = events_;
    outrankingReported = outrankingReportedSession_ == events->sessionId();
    // Oboe has closed the stream. Only a lost device is worth reopening at once; for any other
    // error the session reads as paused, and resume() retries on a new stream. Under the lock, so
    // a resume() that has replaced the stream already is not undone.
    if (!isDeviceLost(error)) {
      isStarted_.store(false, std::memory_order_release);
    }
  }

  if (!isDeviceLost(error)) {
    events->error(std::string(kInputRecoveryFailed) + oboe::convertToText(error));
    return;
  }

  // A higher-ranked capture takes the shared input to its own mic on some devices (Samsung), which
  // ends this stream after every reopen. Only the app can fix it, by using that capture's preset.
  if (!outrankingReported) {
    const auto source = static_cast<int32_t>(stream->getInputPreset());
    if (auto preset = NativeInputRouting::outrankingCapturePreset(source)) {
      bool claimed = false;
      {
        // The query ran unlocked, and a stop or a reroute may have replaced the stream meanwhile.
        std::scoped_lock streamLock(streamMutex_);
        claimed = stream_.get() == stream && outrankingReportedSession_ != events->sessionId();
        if (claimed) {
          outrankingReportedSession_ = events->sessionId();
        }
      }
      if (claimed) {
        events->error(
            "Recorder input was lost while another capture uses androidInputPreset '" + *preset +
            "', which moves it to another microphone on some devices; use that preset.");
      }
    }
  }

  events->lost();
}

void AndroidRecorderInput::onRoutingChanged(
    oboe::AudioStream * /*stream*/,
    const int32_t * /*deviceIds*/,
    int32_t /*numDevices*/) {
  reportCaptureDevice();
}

void AndroidRecorderInput::reportCaptureDevice() {
  std::scoped_lock reportLock(deviceReportMutex_);
  int32_t deviceId = 0;
  {
    std::scoped_lock streamLock(streamMutex_);
    if (stream_ == nullptr) {
      return;
    }
    deviceId = stream_->getDeviceId();
  }
  NativeInputRouting::reportCaptureDevice(deviceId);
}

std::shared_ptr<IRecorderInput> createPlatformRecorderInput(const AudioRecorderOptions &options) {
  return std::make_shared<AndroidRecorderInput>(options);
}

} // namespace audioapi
