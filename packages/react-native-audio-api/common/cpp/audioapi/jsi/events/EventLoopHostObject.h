#pragma once

#include <audioapi/jsi/events/JsEventLoop.h>
#include <audioapi/jsi/utils/HostObject.h>

#include <jsi/jsi.h>
#include <memory>

namespace audioapi {
using namespace facebook;

class EventLoopHostObject : public HostObject {
 public:
  explicit EventLoopHostObject(const std::shared_ptr<JsEventLoop> &eventLoop);

  ~EventLoopHostObject() override;

  JSI_HOST_FUNCTION_DECL(addAudioEventListener);
  JSI_HOST_FUNCTION_DECL(removeAudioEventListener);

 private:
  std::shared_ptr<JsEventLoop> eventLoop_;
};
} // namespace audioapi
