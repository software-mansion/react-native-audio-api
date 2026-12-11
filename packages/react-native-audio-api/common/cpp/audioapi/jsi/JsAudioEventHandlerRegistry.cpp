#include <audioapi/jsi/HostObjects/sources/AudioBufferHostObject.h>
#include <audioapi/jsi/JsAudioEventHandlerRegistry.h>
#include <audioapi/jsi/JsiUtils.h>
#include <cstdio>
#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <variant>

namespace audioapi {

using namespace facebook;

namespace {

using jsiutils::makeObject;
using jsiutils::toJsiValue;

jsi::Object toJsiObject(jsi::Runtime &runtime, const EmptyPayload & /*unused*/) {
  return makeObject(runtime);
}

jsi::Object toJsiObject(jsi::Runtime &runtime, const DoubleValuePayload &payload) {
  return makeObject(runtime, {{"value", payload.value}});
}

jsi::Object toJsiObject(jsi::Runtime &runtime, const BoolValuePayload &payload) {
  return makeObject(runtime, {{"value", payload.value}});
}

jsi::Object toJsiObject(jsi::Runtime &runtime, const InterruptionPayload &payload) {
  return makeObject(
      runtime,
      {{"type", toJsiValue(runtime, payload.type)}, {"shouldResume", payload.shouldResume}});
}

jsi::Object toJsiObject(jsi::Runtime &runtime, const StringPayload &payload) {
  return makeObject(runtime, {{payload.name.c_str(), toJsiValue(runtime, payload.reason)}});
}

jsi::Object toJsiObject(jsi::Runtime &runtime, const BufferEndedPayload &payload) {
  return makeObject(
      runtime,
      {{"bufferId", toJsiValue(runtime, std::to_string(payload.bufferId))},
       {"isLastBufferInQueue", payload.isLastBufferInQueue}});
}

jsi::Object toJsiObject(jsi::Runtime &runtime, const AudioReadyPayload &payload) {
  return makeObject(
      runtime,
      {{"buffer", AudioBufferHostObject::createJsObject(runtime, payload.buffer)},
       {"numFrames", payload.numFrames},
       {"when", payload.when}});
}

} // namespace

JsEventInvoker::JsEventInvoker(std::shared_ptr<JsThreadInvoker> jsInvoker)
    : jsInvoker_(std::move(jsInvoker)) {}

void JsEventInvoker::post(JsThreadWork &&work) const {
  jsInvoker_->invokeAsync(std::move(work));
}

void JsEventInvoker::call(
    jsi::Runtime &runtime,
    const Handler &handler,
    const AudioEventPayload &payload) {
  auto *function = handler.get();
  if (function == nullptr || !function->isFunction(runtime)) {
    return;
  }
  try {
    auto eventObject =
        std::visit([&runtime](const auto &p) { return toJsiObject(runtime, p); }, payload);
    function->call(runtime, eventObject);
  } catch (const jsi::JSError &) {
    fprintf(stderr, "JSError while invoking audio event handler\n");
  } catch (const std::exception &e) {
    fprintf(stderr, "Exception while invoking audio event handler: %s\n", e.what());
  } catch (...) {
    fprintf(stderr, "Unknown exception while invoking audio event handler\n");
  }
}

} // namespace audioapi
