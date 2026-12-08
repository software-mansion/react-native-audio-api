#pragma once

#include <audioapi/events/EventCaller.hpp>

#include <atomic>
#include <cstdint>
#include <memory>

namespace audioapi {

/// @brief EventCaller that dispatches position changed events
/// with interval throttling and optional flush-on-seek behavior.
class PositionChangedDispatcher : private EventCaller<AudioEvent::POSITION_CHANGED> {
 public:
  PositionChangedDispatcher(
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry,
      std::shared_ptr<AudioEventProducer> audioEventProducer,
      int intervalInFrames,
      bool shouldFlush = false);

  using EventCaller::assignCallbackId;
  using EventCaller::getCallbackId;
  using EventCaller::hasCallback;

  void setIntervalInFrames(int intervalInFrames);
  void setIntervalMs(int intervalInMs, float sampleRate);
  void requestFlush();

  void advance(int framesPlayed, double position);

 private:
  void tryDispatch(double position, bool forceFlush);

  std::atomic<bool> shouldFlush_;
  int intervalInFrames_;
  int accumulatedFrames_ = 0;
};

} // namespace audioapi
