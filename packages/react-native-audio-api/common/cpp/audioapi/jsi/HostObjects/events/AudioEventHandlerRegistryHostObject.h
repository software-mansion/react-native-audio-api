#pragma once

#include <audioapi/jsi/HostObject.h>
#include <audioapi/jsi/JsAudioEventHandlerRegistry.h>

#include <audioapi/jsi/JsThreadInvoker.h>
#include <jsi/jsi.h>
#include <memory>

namespace audioapi {
using namespace facebook;

class AudioEventHandlerRegistryHostObject : public HostObject {
 public:
  explicit AudioEventHandlerRegistryHostObject(
      const std::shared_ptr<JsAudioEventHandlerRegistry> &eventHandlerRegistry);

  ~AudioEventHandlerRegistryHostObject() override;

  JSI_HOST_FUNCTION_DECL(addAudioEventListener);
  JSI_HOST_FUNCTION_DECL(removeAudioEventListener);

 private:
  std::shared_ptr<JsAudioEventHandlerRegistry> eventHandlerRegistry_;
};
} // namespace audioapi
