#include <audioapi/utils/events/BufferingStateDispatcher.h>

#include <memory>
#include <utility>

namespace audioapi {

BufferingStateDispatcher::BufferingStateDispatcher(
    const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry,
    std::shared_ptr<AudioEventProducer> audioEventProducer,
    int startThresholdFrames)
    : EventCaller(audioEventHandlerRegistry, std::move(audioEventProducer)),
      startThresholdFrames_(startThresholdFrames) {}

bool BufferingStateDispatcher::isBuffering() const noexcept {
  return isBuffering_.load(std::memory_order_acquire);
}

void BufferingStateDispatcher::advance(bool hasData, int framesToProcess) {
  if (!hasCallback()) {
    return;
  }

  if (hasData) {
    starvedFrames_ = 0;
    if (isBuffering_.exchange(false, std::memory_order_acq_rel)) {
      dispatchFromAudioThread(BoolValuePayload{.value = false});
    }
    return;
  }

  starvedFrames_ += framesToProcess;
  if (!isBuffering_.load(std::memory_order_acquire) && starvedFrames_ >= startThresholdFrames_) {
    isBuffering_.store(true, std::memory_order_release);
    dispatchFromAudioThread(BoolValuePayload{.value = true});
  }
}

void BufferingStateDispatcher::reset() {
  starvedFrames_ = 0;
  if (isBuffering_.exchange(false, std::memory_order_acq_rel) && hasCallback()) {
    dispatchFromAudioThread(BoolValuePayload{.value = false});
  }
}

} // namespace audioapi
