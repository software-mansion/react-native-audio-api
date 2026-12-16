#include <audioapi/HostObjects/OfflineAudioContextHostObject.h>

#include <audioapi/HostObjects/sources/AudioBufferHostObject.h>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/jsi/JsiPromise.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/Result.hpp>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

namespace {

/// An accepted call settles its promise later, from the callback the context was given.
void rejectOnError(const Promise &promise, const Result<NoneType, std::string> &result) {
  if (result.is_err()) {
    promise.reject(result.unwrap_err());
  }
}

} // namespace

OfflineAudioContextHostObject::OfflineAudioContextHostObject(
    int numberOfChannels,
    size_t length,
    float sampleRate,
    const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry,
    jsi::Runtime *runtime,
    const std::shared_ptr<JsCallInvoker> &jsInvoker)
    : BaseAudioContextHostObject(
          std::make_shared<OfflineAudioContext>(
              numberOfChannels,
              length,
              sampleRate,
              audioEventHandlerRegistry),
          runtime,
          jsInvoker,
          numberOfChannels) {
  addFunctions(
      JSI_EXPORT_FUNCTION(OfflineAudioContextHostObject, resume),
      JSI_EXPORT_FUNCTION(OfflineAudioContextHostObject, suspend),
      JSI_EXPORT_FUNCTION(OfflineAudioContextHostObject, startRendering));
}

JSI_HOST_FUNCTION_IMPL(OfflineAudioContextHostObject, resume) {
  return createLifecyclePromise([](BaseAudioContext &context, const Promise &promise) {
    settle(promise, dynamic_cast<OfflineAudioContext &>(context).resume());
  });
}

JSI_HOST_FUNCTION_IMPL(OfflineAudioContextHostObject, suspend) {
  double when = args[0].getNumber();

  return createLifecyclePromise([when](BaseAudioContext &context, const Promise &promise) {
    auto &offlineContext = dynamic_cast<OfflineAudioContext &>(context);
    auto onSuspended = [promise] {
      promise.resolve([](jsi::Runtime &) { return jsi::Value::undefined(); });
    };
    rejectOnError(promise, offlineContext.suspend(when, std::move(onSuspended)));
  });
}

JSI_HOST_FUNCTION_IMPL(OfflineAudioContextHostObject, startRendering) {
  return createLifecyclePromise([](BaseAudioContext &context, const Promise &promise) {
    auto &offlineContext = dynamic_cast<OfflineAudioContext &>(context);
    // Owns the context, so that the rendering finishes even when JS has dropped the context.
    auto onRendered =
        [promise, owner = context.shared_from_this()](const std::shared_ptr<AudioBuffer> &buffer) {
          promise.resolve([buffer](jsi::Runtime &runtime) {
            return AudioBufferHostObject::createJsObject(runtime, buffer);
          });
        };
    rejectOnError(promise, offlineContext.startRendering(std::move(onRendered)));
  });
}

} // namespace audioapi
