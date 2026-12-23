#include <audioapi/core/sources/PositionChangedDispatcher.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/utils/UnitConversion.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace audioapi {

PositionChangedDispatcher::PositionChangedDispatcher(
    const std::shared_ptr<EventDispatcher> &eventDispatcher,
    std::shared_ptr<AudioEventProducer> audioEventProducer,
    int intervalInFrames,
    bool shouldFlush)
    : EventCaller(eventDispatcher, std::move(audioEventProducer)),
      shouldFlush_(shouldFlush),
      intervalInFrames_(intervalInFrames) {}

void PositionChangedDispatcher::setIntervalInFrames(int intervalInFrames) {
  intervalInFrames_ = std::max(0, intervalInFrames);
}

void PositionChangedDispatcher::setIntervalMs(int intervalInMs, float sampleRate) {
  setIntervalInFrames(
      static_cast<int>(dsp::timeToSampleFrame(millisecondsToSeconds(intervalInMs), sampleRate)));
}

void PositionChangedDispatcher::requestFlush() {
  shouldFlush_.store(true, std::memory_order_release);
}

void PositionChangedDispatcher::advance(int framesPlayed, double position) {
  tryDispatch(position, shouldFlush_.load(std::memory_order_acquire));
  accumulatedFrames_ += framesPlayed;
}

void PositionChangedDispatcher::tryDispatch(double position, bool forceFlush) {
  if (hasCallback() && (forceFlush || accumulatedFrames_ > intervalInFrames_)) {
    dispatchFromAudioThread(DoubleValuePayload{.value = position});

    accumulatedFrames_ = 0;
    if (forceFlush) {
      shouldFlush_.store(false, std::memory_order_release);
    }
  }
}

} // namespace audioapi
