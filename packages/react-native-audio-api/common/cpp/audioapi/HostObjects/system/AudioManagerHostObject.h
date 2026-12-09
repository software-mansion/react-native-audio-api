#pragma once

#include <audioapi/jsi/HostObject.h>
#include <audioapi/jsi/JsiPromise.h>
#include <audioapi/system/AudioSystem.h>
#include <audioapi/utils/SerialTaskExecutor.hpp>

#include <jsi/jsi.h>
#include <memory>

namespace audioapi {
using namespace facebook;

/// @brief The JS `__AudioManager`: the platform's audio session, devices and notifications, over
/// the `AudioSystem` its host supplies.
///
/// Holds no state of its own. Setters and promise bodies run in call order on one lane, off the JS
/// thread, so a platform call that blocks (a session activation, a reroute) never stalls JS; the
/// results become JS values on the JS thread. Promises are made here only: the platform returns
/// results.
class AudioManagerHostObject : public HostObject {
 public:
  AudioManagerHostObject(
      jsi::Runtime *runtime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      std::shared_ptr<AudioSystem> audioSystem);

  JSI_HOST_FUNCTION_DECL(getDevicePreferredSampleRate);
  JSI_HOST_FUNCTION_DECL(getSystemVolume);

  JSI_HOST_FUNCTION_DECL(setAudioSessionActivity);
  JSI_HOST_FUNCTION_DECL(setSystemOptions);
  JSI_HOST_FUNCTION_DECL(disableSessionManagement);

  JSI_HOST_FUNCTION_DECL(observeAudioInterruptions);
  JSI_HOST_FUNCTION_DECL(activelyReclaimSession);
  JSI_HOST_FUNCTION_DECL(observeVolumeChanges);

  JSI_HOST_FUNCTION_DECL(getDevicesInfo);
  JSI_HOST_FUNCTION_DECL(setInputDevice);
  JSI_HOST_FUNCTION_DECL(setCommunicationDevice);
  JSI_HOST_FUNCTION_DECL(getCommunicationDevice);

  JSI_HOST_FUNCTION_DECL(showNotification);
  JSI_HOST_FUNCTION_DECL(hideNotification);
  JSI_HOST_FUNCTION_DECL(isNotificationActive);

 private:
  std::shared_ptr<AudioSystem> audioSystem_;
  std::shared_ptr<SerialTaskExecutor> lane_;
  std::shared_ptr<PromiseVendor> promiseVendor_;

  /// Runs @p call, which returns a `SystemResult<T>`, on the lane and settles the returned promise
  /// with it: @p toJs turns the value into JS on the JS thread.
  template <typename T, typename Call, typename ToJs>
  jsi::Value promiseFor(Call &&call, ToJs &&toJs);

  template <typename Call>
  void runOnLane(Call &&call);
};

} // namespace audioapi
