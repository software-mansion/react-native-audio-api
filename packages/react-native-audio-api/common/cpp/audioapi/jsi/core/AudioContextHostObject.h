#pragma once

#include <audioapi/core/types/AudioContextLatencyHint.h>
#include <audioapi/core/types/AudioContextOptions.h>
#include <audioapi/jsi/core/BaseAudioContextHostObject.h>
#include <audioapi/jsi/events/JsEventLoop.h>

#include <jsi/jsi.h>

#include <memory>

namespace audioapi {
using namespace facebook;

class AudioContext;

class AudioContextHostObject : public BaseAudioContextHostObject {
 public:
  explicit AudioContextHostObject(
      float sampleRate,
      AndroidOutputProfile androidOutputProfile,
      const std::shared_ptr<JsEventLoop> &eventLoop,
      jsi::Runtime *runtime,
      AudioContextLatencyHint latencyHint);
  ~AudioContextHostObject() override;

  JSI_HOST_FUNCTION_DECL(close);
  JSI_HOST_FUNCTION_DECL(resume);
  JSI_HOST_FUNCTION_DECL(suspend);
  JSI_HOST_FUNCTION_DECL(createMediaElementSource);

  JSI_PROPERTY_GETTER_DECL(outputLatency);
  JSI_HOST_FUNCTION_DECL(getOutputTimestamp);
  JSI_PROPERTY_GETTER_DECL(baseLatency);
  JSI_PROPERTY_SETTER_DECL(onerror);
};
} // namespace audioapi
