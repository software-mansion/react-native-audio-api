#include <audioapi/jsi/core/OfflineAudioContextHostObject.h>

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/jsi/utils/JsiPromise.h>
#include <audioapi/jsi/utils/JsiUtils.h>
#include <audioapi/utils/Result.hpp>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

namespace {

/// An accepted call settles its promise later, from the callback the context was given.
void rejectOnError(const JsPromiseSettler &settler, const Result<NoneType, std::string> &result) {
  if (result.is_err()) {
    settler.reject(result.unwrap_err());
  }
}

} // namespace

OfflineAudioContextHostObject::OfflineAudioContextHostObject(
    int numberOfChannels,
    size_t length,
    float sampleRate,
    const std::shared_ptr<JsEventLoop> &eventLoop,
    jsi::Runtime *runtime)
    : BaseAudioContextHostObject(
          std::make_shared<OfflineAudioContext>(numberOfChannels, length, sampleRate, eventLoop),
          runtime,
          eventLoop,
          numberOfChannels) {
  addFunctions(
      JSI_EXPORT_FUNCTION(OfflineAudioContextHostObject, resume),
      JSI_EXPORT_FUNCTION(OfflineAudioContextHostObject, suspend),
      JSI_EXPORT_FUNCTION(OfflineAudioContextHostObject, startRendering));
}

JSI_HOST_FUNCTION_IMPL(OfflineAudioContextHostObject, resume) {
  return runAsyncStateChange([](BaseAudioContext &context, const JsPromiseSettler &settler) {
    settle(settler, dynamic_cast<OfflineAudioContext &>(context).resume());
  });
}

JSI_HOST_FUNCTION_IMPL(OfflineAudioContextHostObject, suspend) {
  double when = args[0].getNumber();

  return runAsyncStateChange([when](BaseAudioContext &context, const JsPromiseSettler &settler) {
    auto &offlineContext = dynamic_cast<OfflineAudioContext &>(context);
    auto onSuspended = [settler] {
      settler.resolve([](jsi::Runtime &) { return jsi::Value::undefined(); });
    };
    rejectOnError(settler, offlineContext.suspend(when, std::move(onSuspended)));
  });
}

JSI_HOST_FUNCTION_IMPL(OfflineAudioContextHostObject, startRendering) {
  return runAsyncStateChange([](BaseAudioContext &context, const JsPromiseSettler &settler) {
    auto &offlineContext = dynamic_cast<OfflineAudioContext &>(context);
    // Owns the context, so that the rendering finishes even when JS has dropped the context.
    auto onRendered =
        [settler, owner = context.shared_from_this()](const std::shared_ptr<AudioBuffer> &buffer) {
          settler.resolve(
              [buffer](jsi::Runtime &runtime) { return jsiutils::toJsiValue(runtime, buffer); });
        };
    rejectOnError(settler, offlineContext.startRendering(std::move(onRendered)));
  });
}

} // namespace audioapi
