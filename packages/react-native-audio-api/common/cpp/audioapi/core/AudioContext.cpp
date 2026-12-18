#include <audioapi/core/AudioContext.h>
#include <audioapi/core/AudioPlayer.hpp>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/utils/OutputTimestamp.h>
#include <audioapi/events/AudioEventProducer.h>

#include <memory>
#include <string>

namespace audioapi {

AudioContext::AudioContext(
    float sampleRate,
    AndroidOutputProfile androidOutputProfile,
    const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry,
    AudioContextLatencyHint latencyHint)
    : BaseAudioContext(sampleRate, audioEventHandlerRegistry),
      latencyHint_(latencyHint),
      androidOutputProfile_(androidOutputProfile),
      streamFailures_(
          std::make_shared<StreamFailureReporter>(
              [this](const StreamFailureReporter::IsStillFailed &isStillFailed) {
                onStreamFailure(isStillFailed);
              })),
      onErrorEvent_(audioEventHandlerRegistry) {
  // The render callback can hold a raw `this`: it runs only on the stream's I/O thread, and
  // `~AudioContext` stops the stream and waits in `takeGraphBack()` for every render to
  // return before any member is destroyed, so no render outlives the context.
  audioPlayer_ = createPlatformAudioPlayer(
      [this](DSPAudioBuffer *buf, int n) { processGraph(buf, n); },
      getSampleRate(),
      renderGate_,
      streamFailures_,
      latencyHint_,
      androidOutputProfile_);
}

AudioContext::~AudioContext() {
  // Before `driverMutex_`, which a report in progress takes.
  streamFailures_->disconnect();

  if (!isClosed()) {
    std::scoped_lock lock(driverMutex_);
    stopRendering();
    audioPlayer_->cleanup();
  }
}

Result<NoneType, std::string> AudioContext::close() {
  if (isClosed()) {
    return Err("Cannot close a closed audio context.");
  }

  stopRendering();
  audioPlayer_->cleanup();
  getAudioEventProducer()->release();
  setState(ContextState::CLOSED);
  return Ok(None);
}

Result<NoneType, std::string> AudioContext::resume() {
  if (isClosed()) {
    return Err("Cannot resume a closed audio context.");
  }

  // Not isRendering(): that stays true while the stream is dead or interrupted, and a resume has
  // to restart it.
  if (audioPlayer_->isRunning() || startRendering()) {
    return Ok(None);
  }

  return Err("Failed to resume audio context.");
}

Result<NoneType, std::string> AudioContext::suspend() {
  if (isClosed()) {
    return Err("Cannot suspend a closed audio context.");
  }

  if (isRendering()) {
    stopRendering();
  }

  return Ok(None);
}

double AudioContext::getBaseLatency() const {
  return audioPlayer_->getBaseLatency();
}

double AudioContext::getOutputLatency() const {
  return audioPlayer_->getOutputLatency();
}

AudioTimestamp AudioContext::getOutputTimestamp() const {
  const auto presentation = audioPlayer_->getOutputPresentation();
  if (!presentation) {
    return {};
  }

  return outputTimestampAt(
      *presentation,
      getSampleRate(),
      getCurrentSampleFrame(),
      audioPlayer_->isRunning(),
      audioPlayer_->presentationClockNowNs());
}

void AudioContext::assignOnErrorCallbackId(uint64_t callbackId) {
  onErrorEvent_.assignCallbackId(callbackId);
}

bool AudioContext::startRendering() {
  assertDriverMutexHeld();

  // When restarting a lost stream, the audio thread still owns the graph and may be back already:
  // the flush in here would race it.
  if (!isRendering()) {
    graph_->disableProducerSelfDrain();
  }
  renderGate_->arm();
  if (!audioPlayer_->start()) {
    renderGate_->disarm();
    setState(ContextState::SUSPENDED);
    takeGraphBack();
    return false;
  }

  setState(ContextState::RUNNING);
  return true;
}

void AudioContext::stopRendering() {
  assertDriverMutexHeld();

  renderGate_->disarm();
  setState(ContextState::SUSPENDED);
  audioPlayer_->stop();
  takeGraphBack();
}

void AudioContext::takeGraphBack() {
  renderGate_->waitForQuiescence();
  graph_->enableProducerSelfDrain();
  // safe to call because the caller holds the driver mutex
  processAudioEvents();
}

void AudioContext::onStreamFailure(const StreamFailureReporter::IsStillFailed &isStillFailed) {
  std::scoped_lock lock(driverMutex_);

  // The report may have waited behind a close() or a restart.
  if (isClosed() || !isStillFailed()) {
    return;
  }

  if (isRendering()) {
    stopRendering();
  }

  onErrorEvent_.dispatchEmpty();
  dispatchStateChange(ContextState::SUSPENDED);
}

} // namespace audioapi
