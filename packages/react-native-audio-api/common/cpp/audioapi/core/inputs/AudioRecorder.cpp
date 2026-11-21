#include <audioapi/core/inputs/AudioRecorder.h>

#include <audioapi/core/inputs/IRecorderInput.h>
#include <audioapi/core/inputs/RecorderInputEvents.h>
#include <audioapi/core/inputs/RecorderInputGate.h>
#include <audioapi/core/inputs/RecordingSessionManager.h>
#include <audioapi/core/utils/AudioFileWriter.h>
#include <audioapi/events/EventCaller.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace audioapi {

AudioRecorder::AudioRecorder(
    const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry,
    std::shared_ptr<IRecorderInput> input,
    std::shared_ptr<RecordingSessionManager> sessionManager,
    const std::shared_ptr<const PlatformFileBackend> &fileBackend)
    : input_(std::move(input)),
      inputGate_(
          std::make_shared<RecorderInputGate>(
              [this](const float *const *channels, int channelCount, int numFrames) {
                onInputFrames(channels, channelCount, numFrames);
              })),
      errorEvent_(
          std::make_shared<EventCaller<AudioEvent::RECORDER_ERROR>>(audioEventHandlerRegistry)),
      // Dispatched from the audio thread, so through a lane of its own.
      maxDurationReachedEvent_(
          std::make_unique<EventCaller<AudioEvent::RECORDER_MAX_DURATION_REACHED>>(
              audioEventHandlerRegistry,
              audioEventHandlerRegistry != nullptr
                  ? audioEventHandlerRegistry->createAudioEventProducer()
                  : nullptr)),
      consumers_(errorEvent_, fileBackend != nullptr ? fileBackend : osFileBackend()),
      sessionManager_(std::move(sessionManager)) {}

/// The platform input can outlive the recorder and keeps calling the gate, whose sink holds a raw
/// pointer to it: disarm before any teardown, whatever state the recorder is in.
AudioRecorder::~AudioRecorder() {
  inputGate_->disarmAndWait();
  stop();
}

Result<NoneType, std::string> AudioRecorder::start(std::optional<double> maxDurationSeconds) {
  if (maxDurationSeconds.has_value() &&
      (!std::isfinite(*maxDurationSeconds) || *maxDurationSeconds <= 0.0)) {
    return Err("maxDuration must be a positive number of seconds");
  }

  uint64_t startingSession = 0;
  uint64_t routedGeneration = 0;

  {
    std::scoped_lock controlLock(controlMutex_);

    if (!isIdle()) {
      return Err("Recorder is already recording");
    }

    auto claimResult = sessionManager_->claim(shared_from_this());
    if (claimResult.is_err()) {
      return Err(claimResult.unwrap_err());
    }
    startingSession = session_.id = claimResult.unwrap();
    session_.maxDurationSeconds = maxDurationSeconds;
    session_.hasReachedMaxDuration = false;
    routedGeneration = session_.inputGeneration;
    setSessionState({.phase = Phase::Starting});
  }

  Result<NoneType, std::string> startResult = Ok(None);
  std::shared_ptr<AudioFileWriter> abandoned;
  auto purpose = InputOpenPurpose::StartSession;

  while (true) {
    // With the control mutex released, because it can wait seconds for a Bluetooth link, and every other
    // control path would wait behind it.
    auto route = input_->acquireRoute();

    std::scoped_lock controlLock(controlMutex_);

    // Stopped, or stopped and started again, while the route was on its way.
    if (getSessionState().phase != Phase::Starting || session_.id != startingSession) {
      return Err("Recorder was stopped before it started");
    }

    // A reroute arrived meanwhile: this route was settled before the device changed.
    if (session_.inputGeneration != routedGeneration) {
      routedGeneration = session_.inputGeneration;
      purpose = InputOpenPurpose::ContinueSession;
      continue;
    }

    startResult = openInput(std::move(route), purpose);
    if (startResult.is_ok()) {
      return Ok(None);
    }

    abandoned = endSession();
    break;
  }

  RecorderConsumers::finalize(abandoned);
  return startResult;
}

Result<FileInfo, std::string> AudioRecorder::stop(std::optional<uint64_t> openedGeneration) {
  uint64_t stoppedSession = 0;
  std::shared_ptr<AudioFileWriter> detached;

  {
    std::scoped_lock controlLock(controlMutex_);

    if (isIdle()) {
      return Err("Recorder is not in recording state.");
    }
    if (openedGeneration.has_value() && *openedGeneration != session_.inputGeneration) {
      return Err("Recorder input was reopened since.");
    }

    stoppedSession = session_.id;
    detached = endSession();
  }

  return RecorderConsumers::finalize(detached).map([&](FileInfo recording) {
    sessionManager_->saveRecording(stoppedSession, recording);
    return recording;
  });
}

Result<NoneType, std::string> AudioRecorder::resume() {
  std::scoped_lock controlLock(controlMutex_);

  const auto stateBefore = getSessionState();
  switch (stateBefore.phase) {
    case Phase::Idle:
      return Err("Recorder is not in recording state.");
    case Phase::Starting:
    case Phase::Rerouting:
      // The input opens started once its route is in.
      setSessionState({.phase = stateBefore.phase, .isPaused = false});
      return Ok(None);
    case Phase::Open:
      if (!stateBefore.isPaused && input_->isRunning()) {
        return Ok(None);
      }
      // Paused, or the system stopped the input under a recording session.
      break;
  }

  // The input may come back in another format, so nothing is delivered until the consumers
  // follow it.
  setSessionState({.phase = Phase::Open, .isPaused = true});

  auto resumeResult = input_->resume();
  auto formatResult = input_->getCurrentFormat();

  if (formatResult.is_ok()) {
    // Also after a refused resume: the call may still have reconfigured the input (iOS rebuilds
    // its graph before it tries to start it), and capture can come back later with no
    // notification.
    if (auto repointResult = repointOutputsAt(formatResult.unwrap()); repointResult.is_err()) {
      reportError(repointResult.unwrap_err());
    }
  } else if (resumeResult.is_ok()) {
    // A running input whose format cannot be read would leave the session reading as recording
    // while nothing reaches the consumers, so the resume is undone instead.
    input_->pause();
  }

  const bool isCapturing = resumeResult.is_ok() && formatResult.is_ok();
  setSessionState(isCapturing ? SessionState{.phase = Phase::Open} : stateBefore);

  if (resumeResult.is_err()) {
    return resumeResult;
  }
  return std::move(formatResult)
      .map([](const StreamFormat &) { return None; })
      .map_err([](const std::string &error) {
        return "Recorder input format is unavailable after resuming: " + error;
      });
}

void AudioRecorder::pause() {
  std::scoped_lock controlLock(controlMutex_);

  const auto stateBefore = getSessionState();
  if (stateBefore.isPaused) {
    return;
  }

  switch (stateBefore.phase) {
    case Phase::Idle:
      return;
    case Phase::Starting:
    case Phase::Rerouting:
      setSessionState({.phase = stateBefore.phase, .isPaused = true});
      return;
    case Phase::Open:
      setSessionState({.phase = Phase::Open, .isPaused = true});
      input_->pause();
      return;
  }
}

Result<NoneType, std::string> AudioRecorder::rerouteInput(
    std::optional<uint64_t> openedGeneration) {
  uint64_t failedGeneration = 0;
  auto reopenResult = reopenInput(openedGeneration, failedGeneration);

  if (reopenResult.is_err()) {
    // Bound to the failed opening: the control mutex was released on the way here, and a later
    // reroute may have reopened the input since.
    stop(failedGeneration);
    reportError("Recorder input could not be reopened: " + reopenResult.unwrap_err());
  }
  return reopenResult;
}

void AudioRecorder::onInputFormatChanged(uint64_t openedGeneration) {
  std::scoped_lock controlLock(controlMutex_);

  if (isIdle() || openedGeneration != session_.inputGeneration) {
    return;
  }

  // Unreadable while the platform rebuilds its input graph. The gate is left as it is: arming it
  // would feed frames of an unknown format to the consumers, and disarming it would silence the
  // session for good if no later notification arrives.
  auto formatResult = input_->getCurrentFormat();
  if (formatResult.is_err()) {
    return;
  }

  if (auto repointResult = repointOutputsAt(formatResult.unwrap()); repointResult.is_err()) {
    reportError(repointResult.unwrap_err());
  }
}

void AudioRecorder::onInputFailed(uint64_t openedGeneration, const std::string &reason) {
  {
    std::scoped_lock controlLock(controlMutex_);
    if (isIdle() || openedGeneration != session_.inputGeneration) {
      return;
    }
  }

  reportError("Recorder input could not be recovered: " + reason);
}

Result<NoneType, std::string> AudioRecorder::enableFileOutput(
    std::shared_ptr<AudioFileProperties> properties) {
  std::scoped_lock controlLock(controlMutex_);

  if (!isIdle()) {
    return Err("File output cannot be changed while a recording session is active");
  }

  return consumers_.enableFile(std::move(properties));
}

void AudioRecorder::disableFileOutput() {
  std::shared_ptr<AudioFileWriter> detached;

  {
    std::scoped_lock controlLock(controlMutex_);
    detached = consumers_.disableFile();
  }

  RecorderConsumers::finalize(detached);
}

Result<NoneType, std::string> AudioRecorder::addConsumer(
    const std::shared_ptr<AudioConsumer> &consumer) {
  std::scoped_lock controlLock(controlMutex_);
  return consumers_.add(consumer, session_.format);
}

void AudioRecorder::removeConsumer(const std::shared_ptr<AudioConsumer> &consumer) {
  std::scoped_lock controlLock(controlMutex_);
  consumers_.remove(consumer);
}

void AudioRecorder::setOnErrorCallback(uint64_t callbackId) {
  errorEvent_->assignCallbackId(callbackId);
}

void AudioRecorder::clearOnErrorCallback() {
  errorEvent_->assignCallbackId(0);
}

void AudioRecorder::setOnMaxDurationReachedCallback(uint64_t callbackId) {
  maxDurationReachedEvent_->assignCallbackId(callbackId);
}

void AudioRecorder::clearOnMaxDurationReachedCallback() {
  maxDurationReachedEvent_->assignCallbackId(0);
}

bool AudioRecorder::isIdle() const {
  return getSessionState().phase == Phase::Idle;
}

bool AudioRecorder::isRecording() const {
  return getState() == RecorderState::Recording;
}

bool AudioRecorder::isPaused() const {
  return getState() == RecorderState::Paused;
}

RecorderState AudioRecorder::getState() const {
  const auto current = getSessionState();
  if (current.phase == Phase::Idle) {
    return RecorderState::Idle;
  }
  if (current.isPaused) {
    return RecorderState::Paused;
  }
  // An open input the system stopped (an interrupted iOS session) reads as paused.
  if (current.phase == Phase::Open && !input_->isRunning()) {
    return RecorderState::Paused;
  }
  return RecorderState::Recording;
}

double AudioRecorder::getInputLatency() const {
  if (isIdle()) {
    return 0.0;
  }

  return input_->latency(session_.lastBufferSeconds.load(std::memory_order_relaxed));
}

void AudioRecorder::onInputFrames(const float *const *channels, int channelCount, int numFrames) {
  if (channels == nullptr || numFrames <= 0 ||
      channelCount != session_.format->layout.channelCount || session_.hasReachedMaxDuration) {
    return;
  }

  const double sampleRate = session_.format->layout.sampleRate;
  const int64_t framesLeft = framesLeftBeforeMaxDuration(sampleRate);
  const int framesToDeliver = static_cast<int>(std::min<int64_t>(numFrames, framesLeft));

  session_.lastBufferSeconds.store(numFrames / sampleRate, std::memory_order_relaxed);
  session_.recordedSeconds->fetch_add(framesToDeliver / sampleRate, std::memory_order_relaxed);
  consumers_.write(channels, framesToDeliver);

  if (framesLeft <= numFrames) {
    session_.hasReachedMaxDuration = true;
    maxDurationReachedEvent_->dispatchEmptyFromAudioThread();
  }
}

int64_t AudioRecorder::framesLeftBeforeMaxDuration(double sampleRate) const {
  if (!session_.maxDurationSeconds.has_value()) {
    return std::numeric_limits<int64_t>::max();
  }
  const double secondsLeft =
      *session_.maxDurationSeconds - session_.recordedSeconds->load(std::memory_order_relaxed);
  return std::max<int64_t>(0, std::llround(secondsLeft * sampleRate));
}

AudioRecorder::SessionState AudioRecorder::getSessionState() const {
  return session_.state.load(std::memory_order_acquire);
}

void AudioRecorder::setSessionState(SessionState next) {
  if (!next.feedsOutputs()) {
    inputGate_->disarmAndWait();
  }

  session_.state.store(next, std::memory_order_release);

  if (next.feedsOutputs()) {
    inputGate_->arm();
  }
}

Result<NoneType, std::string> AudioRecorder::repointOutputsAt(const StreamFormat &format) {
  if (format == *session_.format) {
    return Ok(None);
  }

  // Nothing may deliver frames in the old format once the consumers are reprepared for the new one.
  inputGate_->disarmAndWait();
  session_.format = format;
  auto reprepareResult = consumers_.reprepare(format);

  if (getSessionState().feedsOutputs()) {
    inputGate_->arm();
  }
  return reprepareResult;
}

Result<NoneType, std::string> AudioRecorder::reopenInput(
    std::optional<uint64_t> openedGeneration,
    uint64_t &reopenedGeneration) {
  uint64_t closedGeneration = 0;

  {
    std::scoped_lock controlLock(controlMutex_);

    const auto current = getSessionState();
    const bool isStaleOpening =
        openedGeneration.has_value() && *openedGeneration != session_.inputGeneration;
    if (current.phase == Phase::Idle || isStaleOpening) {
      return Ok(None);
    }
    // No input is open yet: the start acquires its route again once this one is in.
    if (current.phase == Phase::Starting) {
      ++session_.inputGeneration;
      return Ok(None);
    }

    // A reroute that arrives while another waits for its route takes over from it.
    if (current.phase == Phase::Open) {
      setSessionState({.phase = Phase::Rerouting, .isPaused = current.isPaused});
    }

    input_->close();
    closedGeneration = ++session_.inputGeneration;
  }
  reopenedGeneration = closedGeneration;

  // With the control mutex released, for the same reason as in start().
  auto route = input_->acquireRoute();

  std::scoped_lock controlLock(controlMutex_);

  // Stopped, or taken over by a later reroute, while the route was on its way.
  if (getSessionState().phase != Phase::Rerouting || session_.inputGeneration != closedGeneration) {
    return Ok(None);
  }

  return openInput(std::move(route), InputOpenPurpose::ContinueSession);
}

Result<NoneType, std::string> AudioRecorder::openInput(RouteLease route, InputOpenPurpose purpose) {
  const bool isPaused = getSessionState().isPaused;

  return input_
      ->open(
          std::move(route),
          purpose,
          inputGate_,
          RecorderInputEvents(weak_from_this(), session_.inputGeneration))
      .and_then([this, isPaused](NoneType) {
        // Paused while the route was on its way: the input opens stopped.
        return isPaused ? Result<NoneType, std::string>::Ok(None) : input_->start();
      })
      .and_then([this](NoneType) {
        // Read only now: starting can reconfigure the input.
        return input_->getCurrentFormat().map_err([](const std::string &error) {
          return "Recorder input format is unavailable: " + error;
        });
      })
      .and_then([this](const StreamFormat &format) {
        // The session's first opening has no consumers prepared yet; a later one carries them over.
        if (!session_.format.has_value()) {
          session_.format = format;
          return consumers_.prepare(format);
        }
        // A later opening reports a failed repoint but stays open.
        return repointOutputsAt(format).or_else([this](const std::string &error) {
          reportError(error);
          return Result<NoneType, std::string>::Ok(None);
        });
      })
      .map([this, isPaused](NoneType) {
        setSessionState({.phase = Phase::Open, .isPaused = isPaused});
        return None;
      });
}

std::shared_ptr<AudioFileWriter> AudioRecorder::endSession() {
  setSessionState({.phase = Phase::Idle});
  input_->close();
  ++session_.inputGeneration;
  session_.format.reset();
  session_.lastBufferSeconds.store(0.0, std::memory_order_relaxed);
  session_.recordedSeconds->store(0.0, std::memory_order_relaxed);

  auto detached = consumers_.detach();
  sessionManager_->release(weak_from_this());
  return detached;
}

void AudioRecorder::reportError(const std::string &message) {
  errorEvent_->dispatch(StringPayload{.name = "message", .reason = message});
}

} // namespace audioapi
