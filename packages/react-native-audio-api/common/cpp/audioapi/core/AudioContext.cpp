#include <audioapi/core/AudioContext.h>
#include <audioapi/core/AudioPlayer.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/utils/OutputTimestamp.h>
#include <audioapi/events/AudioEventProducer.h>

#include <memory>
#include <thread>

namespace audioapi {

AudioContext::AudioContext(
    float sampleRate,
    AndroidOutputProfile androidOutputProfile,
    const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry,
    AudioContextLatencyHint latencyHint,
    int renderQuantumSize)
    : BaseAudioContext(sampleRate, audioEventHandlerRegistry, renderQuantumSize),
      latencyHint_(latencyHint),
      androidOutputProfile_(androidOutputProfile),
      isInitialized_(false),
      onErrorEvent_(audioEventHandlerRegistry) {
  // Context starts SUSPENDED with no audio-thread consumer. Let the producer
  // drain the channels itself until start()/resume() hands draining to the
  // audio callback (same pattern as OfflineAudioContext before rendering).
  getGraph()->enableProducerSelfDrain();
}

AudioContext::~AudioContext() {
  // No player means construction failed before `initialize()`: no driver was ever started.
  if (audioPlayer_ != nullptr && getState() != ContextState::CLOSED) {
    std::scoped_lock lock(driverMutex_);
    stopDriver();
  }
}

void AudioContext::initialize(const AudioDestinationNode *destination) {
  BaseAudioContext::initialize(destination);
  audioPlayer_ = createPlatformAudioPlayer(
      [this](DSPAudioBuffer *buf, int n) { processGraph(buf, n); },
      getSampleRate(),
      destination_->getChannelCount(),
      getRenderQuantumSize(),
      currentRenders_,
      std::static_pointer_cast<AudioContext>(shared_from_this()),
      &driverMutex_,
      latencyHint_,
      androidOutputProfile_);
}

bool AudioContext::tryStartDriver() {
  assertDriverMutexHeld();

  if (getState() == ContextState::CLOSED) {
    return false;
  }

  if (isInitialized_.load(std::memory_order_acquire)) {
    return false;
  }

  getGraph()->disableProducerSelfDrain();

  if (audioPlayer_->start()) {
    isInitialized_.store(true, std::memory_order_release);
    // Publish RUNNING here so the visible state
    // never reports SUSPENDED while the graph is actually rendering;
    setState(ContextState::RUNNING);
    return true;
  }

  getGraph()->enableProducerSelfDrain();
  return false;
}

void AudioContext::close(std::unique_ptr<ContextStateResolver> promise) {
  if (getState() == ContextState::CLOSED) {
    promise->reject("Cannot close a closed audio context.");
    return;
  }

  stopDriver();
  getAudioEventProducer()->release();
  promise->resolve();
}

void AudioContext::stopDriver() {
  audioPlayer_->stop();
  waitForRenderQuiescence();

  // No audio-thread consumer after stop; allow producer self-drain for any
  // remaining graph mutations (and flush events already queued).
  getGraph()->enableProducerSelfDrain();

  // safe to call because the caller holds the driver mutex
  processAudioEvents();
  audioPlayer_->cleanup();
}

bool AudioContext::resume(std::unique_ptr<ContextStateResolver> promise) {
  if (getState() == ContextState::CLOSED) {
    promise->reject("Cannot resume a closed audio context.");
    return false;
  }

  if (getState() == ContextState::RUNNING && isDriverRunning()) {
    promise->resolve();
    return true;
  }

  bool result = false;
  if (isInitialized_.load(std::memory_order_acquire)) {
    getGraph()->disableProducerSelfDrain();
    if (audioPlayer_->resume()) {
      result = true;
    } else {
      getGraph()->enableProducerSelfDrain();
    }
  } else {
    result = tryStartDriver();
  }

  if (result) {
    // Visible RUNNING is applied inside the resolver
    promise->resolve();
  } else {
    promise->reject("Failed to resume audio context.");
  }
  return result;
}

bool AudioContext::suspend(std::unique_ptr<ContextStateResolver> promise) {
  // Control-message body: no locking (see `close`).
  if (getState() == ContextState::CLOSED) {
    promise->reject("Cannot suspend a closed audio context.");
    return false;
  }

  if (getState() != ContextState::SUSPENDED) {
    audioPlayer_->suspend();
    waitForRenderQuiescence();

    // Audio callback is no longer the consumer; enable self-drain so graph
    // mutations while suspended cannot fill the bounded channel and block.
    getGraph()->enableProducerSelfDrain();
    processAudioEvents();
  }

  // Visible SUSPENDED is applied inside the resolver
  promise->resolve();
  return true;
}

bool AudioContext::start() {
  if (isInitialized_.load(std::memory_order_acquire)) {
    return false;
  }

  assertDriverMutexHeld();
  return tryStartDriver();
}

void AudioContext::waitForRenderQuiescence() const {
  assertDriverMutexHeld();
  while (currentRenders_.load(std::memory_order_acquire) != 0) {
    std::this_thread::yield();
  }
}

bool AudioContext::isDriverRunning() const {
  return audioPlayer_ != nullptr && audioPlayer_->isRunning();
}

double AudioContext::getBaseLatency() const {
  if (audioPlayer_ == nullptr) {
    return 0.0;
  }

  return audioPlayer_->getBaseLatency();
}

AudioTimestamp AudioContext::getOutputTimestamp() const {
  if (audioPlayer_ == nullptr) {
    return {};
  }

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

double AudioContext::getOutputLatency() const {
  if (audioPlayer_ == nullptr) {
    return 0.0;
  }

  return audioPlayer_->getOutputLatency();
}

void AudioContext::assignOnErrorCallbackId(uint64_t callbackId) {
  onErrorEvent_.assignCallbackId(callbackId);
}

void AudioContext::onStreamFail() {
  assertDriverMutexHeld();

  audioPlayer_->stop();
  waitForRenderQuiescence();

  // The failed driver was the only consumer of the graph channels.
  getGraph()->enableProducerSelfDrain();

  // safe to call because the driver mutex is held
  processAudioEvents();

  isInitialized_.store(false, std::memory_order_release);

  onErrorEvent_.dispatchEmpty();
}

} // namespace audioapi
