#include <android/log.h>
#include <audioapi/android/core/AndroidAudioPlayer.h>
#include <audioapi/android/utils/AndroidLogTag.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/Macros.h>

#include <sched.h>

#include <time.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

namespace audioapi {

namespace {

PerformanceMode performanceModeFor(AudioContextLatencyHint latencyHint) {
  switch (latencyHint) {
    case AudioContextLatencyHint::INTERACTIVE:
      return PerformanceMode::LowLatency;
    case AudioContextLatencyHint::BALANCED:
      return PerformanceMode::None;
    case AudioContextLatencyHint::PLAYBACK:
      return PerformanceMode::PowerSaving;
  }
  return PerformanceMode::LowLatency;
}

/// Exclusive bypasses the mixer and its effects (echo-cancellation reference included).
SharingMode sharingModeFor(AudioContextLatencyHint latencyHint, AndroidOutputProfile profile) {
  return latencyHint == AudioContextLatencyHint::INTERACTIVE &&
          profile != AndroidOutputProfile::VoiceCommunication
      ? SharingMode::Exclusive
      : SharingMode::Shared;
}

/// About one second of 128-frame callbacks at 48 kHz.
constexpr uint32_t CALLBACKS_BETWEEN_AFFINITY_CHECKS = 375;

} // namespace

AndroidAudioPlayer::AndroidAudioPlayer(
    const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
    float sampleRate,
    const std::shared_ptr<AudioThreadGate> &renderGate,
    const std::shared_ptr<StreamFailureReporter> &streamFailures,
    AudioContextLatencyHint latencyHint,
    AndroidOutputProfile outputProfile)
    : AudioPlayer(renderAudio, sampleRate, renderGate, streamFailures, latencyHint),
      outputProfile_(outputProfile) {}

bool AndroidAudioPlayer::openAudioStreamLocked() {
  AudioStreamBuilder builder;

  builder.setSharingMode(sharingModeFor(latencyHint_, outputProfile_))
      ->setFormat(AudioFormat::Float)
      ->setFormatConversionAllowed(true)
      ->setPerformanceMode(performanceModeFor(latencyHint_))
      ->setChannelCount(DEFAULT_CHANNEL_COUNT)
      ->setSampleRateConversionQuality(SampleRateConversionQuality::Medium)
      ->setFramesPerDataCallback(RENDER_QUANTUM_SIZE)
      ->setDataCallback(shared_from_this())
      ->setErrorCallback(shared_from_this())
      ->setSampleRate(static_cast<int>(sampleRate_));

  switch (outputProfile_) {
    case AndroidOutputProfile::Media:
      break;
    case AndroidOutputProfile::Game:
      builder.setUsage(Usage::Game);
      break;
    case AndroidOutputProfile::VoiceCommunication:
      builder.setUsage(Usage::VoiceCommunication)->setContentType(ContentType::Speech);
      break;
  }

  auto result = builder.openStream(mStream_);
  if (result != oboe::Result::OK || mStream_ == nullptr) {
    __android_log_print(
        ANDROID_LOG_ERROR,
        RN_AUDIO_API_LOG_TAG("AndroidAudioPlayer"),
        "Failed to open stream: %s",
        oboe::convertToText(result));
    return false;
  }

  mStream_->setPerformanceHintEnabled(true);
  return true;
}

bool AndroidAudioPlayer::rebuildStreamLocked() {
  cleanupLocked();
  return openAudioStreamLocked();
}

bool AndroidAudioPlayer::startStreamLocked() {
  streamStartedAtNs_ = steadyClockNowNs();
  beginOutputGeneration();
  return mStream_ != nullptr && mStream_->requestStart() == oboe::Result::OK;
}

bool AndroidAudioPlayer::start() {
  std::scoped_lock lock(streamMutex_);
  if (isRunningLocked() || startStreamLocked()) {
    return true;
  }

  // No stream yet, or one that died while paused: Oboe reports a disconnect only through the
  // callback thread, which a paused stream does not have.
  return rebuildStreamLocked() && startStreamLocked();
}

void AndroidAudioPlayer::stop() {
  std::scoped_lock lock(streamMutex_);
  if (mStream_ != nullptr) {
    // Not requestStop(): a pause keeps the buffered audio for the next start().
    mStream_->requestPause();
  }
}

void AndroidAudioPlayer::cleanup() {
  std::scoped_lock lock(streamMutex_);
  cleanupLocked();
}

void AndroidAudioPlayer::cleanupLocked() {
  lastCallbackFrameCount_.store(0, std::memory_order_release);

  if (mStream_ != nullptr) {
    mStream_->close();
    mStream_.reset();
  }
}

bool AndroidAudioPlayer::isRunning() const {
  std::scoped_lock lock(streamMutex_);
  return isRunningLocked();
}

bool AndroidAudioPlayer::isRunningLocked() const {
  return mStream_ != nullptr && mStream_->getState() == oboe::StreamState::Started &&
      renderGate_->isArmed();
}

DataCallbackResult
AndroidAudioPlayer::onAudioReady(AudioStream *oboeStream, void *audioData, int32_t numFrames) {
  const auto pass = renderGate_->enter();

  if (numFrames > 0) {
    lastCallbackFrameCount_.store(numFrames, std::memory_order_release);
  }

  keepAudioThreadOnOneCore();

  // Oboe counts a device write into getFramesWritten() only after the device callback returns.
  const auto framesWritten = oboeStream->getFramesWritten();
  if (framesWritten != lastFramesWritten_) {
    // Oboe's block adapter holds back less than one block of what we rendered for the previous
    // write. Anything else means the position jumped (new stream, AAudio skipping an underrun).
    const auto framesHeldByAdapter = streamFramesDelivered_ - framesWritten;
    if (framesHeldByAdapter < 0 || framesHeldByAdapter >= RENDER_QUANTUM_SIZE) {
      streamFramesDelivered_ = framesWritten;
    }
    lastFramesWritten_ = framesWritten;
  }

  auto *output = static_cast<float *>(audioData);
  const auto channelCount = oboeStream->getChannelCount();

  if (pass.isAdmitted()) {
    renderOutput(
        numFrames,
        OutputTime{.hostTimeNs = steadyClockNowNs(), .streamFrame = streamFramesDelivered_},
        [output, channelCount](
            const DSPAudioBuffer &source, int sourceStart, int outputStart, int frames) {
          source.interleaveTo(
              output + (static_cast<ptrdiff_t>(outputStart) * channelCount), frames, sourceStart);
        });
  } else {
    std::fill_n(output, static_cast<size_t>(numFrames) * channelCount, 0.0f);
  }
  streamFramesDelivered_ += numFrames;

  return DataCallbackResult::Continue;
}

void AndroidAudioPlayer::keepAudioThreadOnOneCore() {
  if (callbacksUntilAffinityCheck_ > 0) {
    --callbacksUntilAffinityCheck_;
    return;
  }
  callbacksUntilAffinityCheck_ = CALLBACKS_BETWEEN_AFFINITY_CHECKS;

  cpu_set_t current;
  CPU_ZERO(&current);
  if (sched_getaffinity(0, sizeof(current), &current) == 0 && CPU_COUNT(&current) == 1) {
    return;
  }

  cpu_set_t thisCore;
  CPU_ZERO(&thisCore);
  CPU_SET(sched_getcpu(), &thisCore);
  sched_setaffinity(0, sizeof(thisCore), &thisCore);
}

void AndroidAudioPlayer::onErrorAfterClose(oboe::AudioStream * /*stream*/, oboe::Result error) {
  switch (error) {
    case oboe::Result::ErrorDisconnected:
    case oboe::Result::ErrorTimeout:
    case oboe::Result::ErrorInternal:
    case oboe::Result::ErrorNoService:
      break;
    default:
      return;
  }

  // report() would deadlock on its own mutex if it was called again inside a running report. Oboe
  // 1.9.3 cannot cause that: it calls this once per stream, on a new thread, even when the stream
  // that recovery has just rebuilt fails too.
  streamFailures_->report([this] { return recoverFromError(); });
}

bool AndroidAudioPlayer::recoverFromError() {
  std::scoped_lock lock(streamMutex_);

  // The error thread is detached and can arrive late: if a restart or a concurrent
  // recovery already replaced the stream, don't tear down the healthy new stream.
  // Comparing addresses would not tell: Oboe keeps only the inner stream of a converting one alive
  // here, so the new stream may reuse the address. A failed stream is always closed by now.
  if (mStream_ == nullptr || mStream_->getState() != oboe::StreamState::Closed) {
    return false;
  }

  // Check if the stream was expected to be running when the error occurred
  const bool wasRunning = renderGate_->isArmed();

  // The stream's own error: the one reported may belong to a stream this one has replaced.
  const bool wasDisconnected =
      mStream_->getLastErrorCallbackResult() == oboe::Result::ErrorDisconnected;

  // Best effort rebuild; a suspended context keeps the rebuilt stream paused until resume().
  if (wasDisconnected && rebuildStreamLocked() && (!wasRunning || startStreamLocked())) {
    return false;
  }

  // A dead stream cannot be restarted: drop it, so the next start() or resume() opens a new one.
  // If nothing was playing, there is no failure to report.
  cleanupLocked();
  return wasRunning;
}

double AndroidAudioPlayer::getBaseLatency() const {
  std::scoped_lock lock(streamMutex_);
  return getBaseLatencyLocked();
}

double AndroidAudioPlayer::getBaseLatencyLocked() const {
  if (!isRunningLocked()) {
    return 0.0;
  }

  int32_t frames = lastCallbackFrameCount_.load(std::memory_order_acquire);
  if (frames <= 0) {
    frames = mStream_->getFramesPerBurst();
  }
  if (frames <= 0) {
    frames = RENDER_QUANTUM_SIZE;
  }
  return static_cast<double>(frames) / static_cast<double>(sampleRate_);
}

std::optional<OutputPresentation> AndroidAudioPlayer::getOutputPresentation() {
  // Held across the anchor read: recovery swaps mStream_ and begins a new output generation under
  // it, so a generation match also means the anchor came from the current mStream_.
  std::scoped_lock lock(streamMutex_);
  const auto anchor = latestOutputAnchor();
  if (!anchor) {
    return std::nullopt;
  }

  // A device timestamp from before the start is AAudio's stale pre-pause report.
  if (isRunningLocked()) {
    const auto presented = mStream_->getTimestamp(CLOCK_MONOTONIC);
    if (presented && presented.value().timestamp >= streamStartedAtNs_) {
      return OutputPresentation{
          .contextFrame =
              anchor->contextFrame + (presented.value().position - anchor->time.streamFrame),
          .presentationTimeNs = presented.value().timestamp};
    }
  }

  const auto outputLatencyNs =
      static_cast<std::int64_t>(std::llround(getOutputLatencyLocked() * 1e9));
  return OutputPresentation{
      .contextFrame = anchor->contextFrame,
      .presentationTimeNs = anchor->time.hostTimeNs + outputLatencyNs};
}

double AndroidAudioPlayer::getOutputLatency() const {
  std::scoped_lock lock(streamMutex_);
  return getOutputLatencyLocked();
}

double AndroidAudioPlayer::getOutputLatencyLocked() const {
  if (!isRunningLocked()) {
    return 0.0;
  }

  const double baseLatency = getBaseLatencyLocked();
  const auto latencyMs = mStream_->calculateLatencyMillis();
  return latencyMs ? std::max(latencyMs.value() / 1000.0, baseLatency) : baseLatency;
}

std::shared_ptr<AudioPlayer> createPlatformAudioPlayer(
    const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
    float sampleRate,
    const std::shared_ptr<AudioThreadGate> &renderGate,
    const std::shared_ptr<StreamFailureReporter> &streamFailures,
    AudioContextLatencyHint latencyHint,
    AndroidOutputProfile outputProfile) {
  return std::make_shared<AndroidAudioPlayer>(
      renderAudio, sampleRate, renderGate, streamFailures, latencyHint, outputProfile);
}

} // namespace audioapi
