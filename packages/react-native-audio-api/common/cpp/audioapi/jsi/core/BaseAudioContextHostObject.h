#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/jsi/utils/HostObject.h>
#include <audioapi/jsi/utils/JsiPromise.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/Result.hpp>

#include <jsi/jsi.h>
#include <concepts>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {
using namespace facebook;

class AudioDestinationNodeHostObject;
class AudioListenerHostObject;

class BaseAudioContextHostObject : public HostObject {
 public:
  explicit BaseAudioContextHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      jsi::Runtime *runtime,
      const std::shared_ptr<JsEventLoop> &eventLoop,
      int destinationChannelCount = DEFAULT_CHANNEL_COUNT);

  ~BaseAudioContextHostObject() override;

  JSI_PROPERTY_GETTER_DECL(destination);
  JSI_PROPERTY_GETTER_DECL(state);
  JSI_PROPERTY_SETTER_DECL(onstatechange);

  JSI_PROPERTY_GETTER_DECL(listener);
  JSI_PROPERTY_GETTER_DECL(sampleRate);
  JSI_PROPERTY_GETTER_DECL(currentTime);

  JSI_HOST_FUNCTION_DECL(createRecorderAdapter);
  JSI_HOST_FUNCTION_DECL(createOscillator);
  JSI_HOST_FUNCTION_DECL(createConstantSource);
  JSI_HOST_FUNCTION_DECL(createGain);
  JSI_HOST_FUNCTION_DECL(createStereoPanner);
  JSI_HOST_FUNCTION_DECL(createPanner);
  JSI_HOST_FUNCTION_DECL(createBiquadFilter);
  JSI_HOST_FUNCTION_DECL(createIIRFilter);
  JSI_HOST_FUNCTION_DECL(createBufferSource);
  JSI_HOST_FUNCTION_DECL(createStreamSource);
  JSI_HOST_FUNCTION_DECL(createBufferQueueSource);
  JSI_HOST_FUNCTION_DECL(createPeriodicWave);
  JSI_HOST_FUNCTION_DECL(createAnalyser);
  JSI_HOST_FUNCTION_DECL(createConvolver);
  JSI_HOST_FUNCTION_DECL(createWaveShaper);
  JSI_HOST_FUNCTION_DECL(createDelay);
  JSI_HOST_FUNCTION_DECL(createChannelMerger);
  JSI_HOST_FUNCTION_DECL(createChannelSplitter);

  /// @brief Access the underlying C++ audio context.
  /// @return The underlying C++ audio context.
  [[nodiscard]] const std::shared_ptr<BaseAudioContext> &getContext() const {
    return context_;
  }

 protected:
  /// @brief Queues a lifecycle operation (resume / suspend / close / startRendering) on the
  /// vendor's serial lane and returns its JS promise. @p operation settles the promise through
  /// the settler it is handed, or keeps a copy to settle it later.
  /// Runs under the context's driver mutex, in the order JS issued the calls, and the captured
  /// context keeps itself alive until its queued operation has run.
  template <std::invocable<BaseAudioContext &, const JsPromiseSettler &> Operation>
  jsi::Value runAsyncStateChange(Operation &&operation) {
    return promiseVendor_->runAsync(
        [context = context_,
         operation = std::forward<Operation>(operation)](const JsPromiseSettler &settler) {
          context->runLifecycleOperation([&] { operation(*context, settler); });
        });
  }

  /// Settles the promise of an operation that finishes before it returns.
  static void settle(const JsPromiseSettler &settler, const Result<NoneType, std::string> &result);

  std::shared_ptr<BaseAudioContext> context_;
  std::shared_ptr<PromiseVendor> promiseVendor_;

  std::shared_ptr<AudioDestinationNodeHostObject> destination_;
  std::shared_ptr<AudioListenerHostObject> listener_;
};
} // namespace audioapi
