#include <audioapi/core/OfflineAudioContext.h>

#include <audioapi/core/AudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/events/AudioEventProducer.h>
#include <audioapi/utils/AudioArray.hpp>

#include <audioapi/core/types/ContextState.h>
#include <algorithm>
#include <cassert>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace audioapi {

OfflineAudioContext::OfflineAudioContext(
    int numberOfChannels,
    size_t length,
    float sampleRate,
    const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry)
    : BaseAudioContext(sampleRate, audioEventHandlerRegistry),
      length_(length),
      audioBuffer_(
          std::make_shared<DSPAudioBuffer>(RENDER_QUANTUM_SIZE, numberOfChannels, sampleRate)),
      resultBuffer_(std::make_shared<AudioBuffer>(length, numberOfChannels, sampleRate)) {}

OfflineAudioContext::~OfflineAudioContext() {
  /// No lifecycle operation can still be pending here: each one holds a shared_ptr to the
  /// context while queued on the HostObject's promise lane.
  if (!renderThread_.joinable()) {
    return;
  }

  if (renderThread_.get_id() == std::this_thread::get_id()) {
    // The render thread drops the context's last reference itself when it releases
    // `onRendered`. Self-join would throw; the thread is already past its render loop,
    // so let it finish unobserved.
    renderThread_.detach();
    return;
  }

  {
    // Under the mutex, so a render thread is either running or fully slept.
    std::scoped_lock lock(driverMutex_);
    stopRendering_ = true;
  }
  resumed_.notify_one();
  renderThread_.join();
}

Result<NoneType, std::string> OfflineAudioContext::resume() {
  if (!renderingStarted_ || isClosed()) {
    return Err("Cannot resume an offline audio context that is not started or already closed.");
  }

  if (!isRendering()) {
    graph_->disableProducerSelfDrain();
    setState(ContextState::RUNNING);
    resumed_.notify_one();
  }

  return Ok(None);
}

Result<NoneType, std::string> OfflineAudioContext::suspend(
    double when,
    OnStateReached onSuspended) {
  const double exactFrame = when * getSampleRate();
  // Converting a negative, infinite or NaN value to an integer is undefined behaviour.
  const bool isInRange = exactFrame >= 0 && exactFrame < static_cast<double>(length_);
  auto frame = isInRange ? static_cast<size_t>(exactFrame) : 0;
  frame = RENDER_QUANTUM_SIZE * ((frame + RENDER_QUANTUM_SIZE - 1) / RENDER_QUANTUM_SIZE);

  if (frame == 0 || frame <= getCurrentSampleFrame() || frame >= length_) {
    return Err("The suspend time must be within the remaining render duration.");
  }

  if (scheduledSuspends_.contains(frame)) {
    return Err(
        "Cannot schedule more than one suspend at the same frame " + std::to_string(frame) + " (" +
        std::to_string(when) + " seconds)");
  }

  scheduledSuspends_.emplace(frame, std::move(onSuspended));
  return Ok(None);
}

Result<NoneType, std::string> OfflineAudioContext::startRendering(OnRendered onRendered) {
  if (renderingStarted_) {
    return Err("Offline audio rendering has already started.");
  }

  renderingStarted_ = true;
  onRendered_ = std::move(onRendered);
  graph_->disableProducerSelfDrain();
  setState(ContextState::RUNNING);
  renderThread_ = std::thread([this] { renderUntilFinished(); });
  return Ok(None);
}

void OfflineAudioContext::renderUntilFinished() {
  while (getCurrentSampleFrame() < length_) {
    // taken per quantum, so control messages and lifecycle operations can interleave
    std::unique_lock driverLock(driverMutex_);
    if (stopRendering_) {
      return;
    }

    renderQuantum();

    auto suspend = scheduledSuspends_.find(getCurrentSampleFrame());
    if (suspend == scheduledSuspends_.end()) {
      continue;
    }

    assert(getCurrentSampleFrame() < length_);
    const auto onSuspended = std::move(suspend->second);
    scheduledSuspends_.erase(suspend);
    processAudioEvents();
    // Nothing consumes graph events while suspended, so let the producer self-drain the
    // mutations made from the suspend callback until resume() hands draining back.
    graph_->enableProducerSelfDrain();
    setState(ContextState::SUSPENDED);
    // Under `driverMutex_`, so a resume() answering this suspend cannot run until the suspended
    // state and its `statechange` are both out.
    onSuspended();
    dispatchStateChange(ContextState::SUSPENDED);

    resumed_.wait(driverLock, [this] { return isRendering() || stopRendering_; });
  }

  // May own this context, so leaving this function may destroy it. Declared before the lock, which
  // has to be released by then.
  const auto onRendered = std::exchange(onRendered_, nullptr);
  std::scoped_lock lock(driverMutex_);
  getAudioEventProducer()->release();
  setState(ContextState::CLOSED);
  // JS can still change the graph, and its nodes are yet to be collected.
  graph_->enableProducerSelfDrain();
  onRendered(resultBuffer_);
  dispatchStateChange(ContextState::CLOSED);
}

void OfflineAudioContext::renderQuantum() {
  // Read before processGraph(), which advances it.
  const auto startFrame = getCurrentSampleFrame();
  const int framesToProcess = std::min(static_cast<int>(length_ - startFrame), RENDER_QUANTUM_SIZE);

  processGraph(audioBuffer_.get(), framesToProcess);
  resultBuffer_->copy(*audioBuffer_, 0, startFrame, framesToProcess);
}

std::shared_ptr<ConvolverThreadPool> OfflineAudioContext::getConvolverThreadPool() {
  return nullptr;
}

} // namespace audioapi
