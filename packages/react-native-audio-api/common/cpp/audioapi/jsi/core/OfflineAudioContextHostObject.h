#pragma once

#include <audioapi/jsi/core/BaseAudioContextHostObject.h>
#include <audioapi/jsi/events/JsEventLoop.h>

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
      const std::shared_ptr<JsEventLoop> &eventLoop,
      jsi::Runtime *runtime);

  JSI_HOST_FUNCTION_DECL(resume);
  JSI_HOST_FUNCTION_DECL(suspend);
  JSI_HOST_FUNCTION_DECL(startRendering);
};
} // namespace audioapi
