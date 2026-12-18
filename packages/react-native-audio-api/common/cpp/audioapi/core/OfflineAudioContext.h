#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/Macros.h>
#include <audioapi/utils/Result.hpp>

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>

namespace audioapi {

class OfflineAudioContext : public BaseAudioContext {
 public:
  explicit OfflineAudioContext(
      int numberOfChannels,
      size_t length,
      float sampleRate,
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry);
  ~OfflineAudioContext() override;
  DELETE_COPY_AND_MOVE(OfflineAudioContext);

  using OnStateReached = std::function<void()>;
  using OnRendered = std::function<void(const std::shared_ptr<AudioBuffer> &)>;

  /// @note Call the lifecycle methods through `runLifecycleOperation()`.
  [[nodiscard]] Result<NoneType, std::string> resume();
  /// The callbacks run on the render thread, under `driverMutex_`, once the state has changed.
  /// They never run after an error.
  [[nodiscard]] Result<NoneType, std::string> suspend(double when, OnStateReached onSuspended);
  /// @note @p onRendered may own this context: releasing it is the last thing the render thread
  /// does.
  [[nodiscard]] Result<NoneType, std::string> startRendering(OnRendered onRendered);

  /// @brief Always null, so convolver tails are computed inline on the render thread.
  std::shared_ptr<ConvolverThreadPool> getConvolverThreadPool() override;

 private:
  std::unordered_map<size_t, OnStateReached> scheduledSuspends_;
  OnRendered onRendered_;
  bool renderingStarted_{false};

  const size_t length_;

  std::shared_ptr<DSPAudioBuffer> audioBuffer_;
  std::shared_ptr<AudioBuffer> resultBuffer_;

  /// The only render worker, spawned by `startRendering` and parked on `resumed_` across every
  /// scheduled suspend. Owned: it captures `this`, so the destructor must be able to stop and
  /// join it before members are torn down.
  std::thread renderThread_;
  /// Set by the destructor to end the render loop. Guarded by `driverMutex_`.
  bool stopRendering_{false};

  /// Wakes the parked render thread; paired with `driverMutex_`.
  std::condition_variable resumed_;

  void renderUntilFinished();
  /// @note `driverMutex_` must be held.
  void renderQuantum();
};

} // namespace audioapi
