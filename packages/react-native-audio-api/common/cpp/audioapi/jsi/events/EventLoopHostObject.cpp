#include <audioapi/jsi/events/EventLoopHostObject.h>
#include <audioapi/jsi/utils/JsiUtils.h>

#include <audioapi/core/types/EnumParser.h>
#include <audioapi/jsi/events/JsEventLoop.h>
#include <memory>

namespace audioapi {

EventLoopHostObject::EventLoopHostObject(const std::shared_ptr<JsEventLoop> &eventLoop)
    : eventLoop_(eventLoop) {
  addFunctions(
      JSI_EXPORT_FUNCTION(EventLoopHostObject, addAudioEventListener),
      JSI_EXPORT_FUNCTION(EventLoopHostObject, removeAudioEventListener));
}

// Key function: this out-of-line definition is what pins the vtable and typeinfo to this
// translation unit. Keep it out-of-line — defaulting it in the header would make it inline
// again and bring the duplicate-typeinfo problem back.
EventLoopHostObject::~EventLoopHostObject() = default;

JSI_HOST_FUNCTION_IMPL(EventLoopHostObject, addAudioEventListener) {
  auto eventName = args[0].getString(runtime).utf8(runtime);
  auto listenerId = eventLoop_->addListener(
      enum_parser::audioEventFromString(eventName),
      RuntimeBound<jsi::Function>(runtime, args[1].getObject(runtime).getFunction(runtime)));

  return jsiutils::toJsiValue(runtime, std::to_string(listenerId));
}

JSI_HOST_FUNCTION_IMPL(EventLoopHostObject, removeAudioEventListener) {
  auto eventName = args[0].getString(runtime).utf8(runtime);
  uint64_t listenerId = std::stoull(args[1].getString(runtime).utf8(runtime));

  eventLoop_->removeListener(enum_parser::audioEventFromString(eventName), listenerId);

  return jsi::Value::undefined();
}

} // namespace audioapi
