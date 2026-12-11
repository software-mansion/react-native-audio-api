#pragma once

#include <audioapi/events/AudioEventDispatcher.h>
#include <audioapi/jsi/HostObjects/BaseAudioContextHostObject.h>

#include <jsi/jsi.h>
#include <memory>

namespace audioapi {
using namespace facebook;

class OfflineAudioContext;

class OfflineAudioContextHostObject : public BaseAudioContextHostObject {
 public:
  explicit OfflineAudioContextHostObject(
      int numberOfChannels,
      size_t length,
      float sampleRate,
      const std::shared_ptr<AudioEventDispatcher> &audioEventHandlerRegistry,
      jsi::Runtime *runtime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker);

  JSI_HOST_FUNCTION_DECL(resume);
  JSI_HOST_FUNCTION_DECL(suspend);
  JSI_HOST_FUNCTION_DECL(startRendering);
};
} // namespace audioapi
