#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/types/ContextState.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/jsi/HostObject.h>
#include <audioapi/jsi/JsContextPromise.hpp>
#include <audioapi/jsi/JsiPromise.h>

#include <jsi/jsi.h>
#include <concepts>
#include <cstddef>
#include <memory>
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
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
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
  JSI_HOST_FUNCTION_DECL(createFileSource);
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
  /// vendor's serial lane and returns its JS promise. A successful settle moves the context to
  /// @p nextState; @p Resolver fixes what the promise resolves with, `undefined` by default.
  /// Runs under the context's driver mutex, in the order JS issued the calls, and the captured
  /// context keeps itself alive until its queued operation has run.
  template <
      typename Resolver = ContextStateResolver,
      LifecycleOperation<std::unique_ptr<Resolver>> Operation>
    requires ContextPromiseResolverPtr<std::unique_ptr<Resolver>>
  jsi::Value createLifecyclePromise(ContextState nextState, Operation &&operation) {
    return promiseVendor_->createAsyncPromise(
        [context = context_, nextState, operation = std::forward<Operation>(operation)](
            Promise &&promise) {
          auto resolver = std::make_unique<Resolver>(
              std::make_unique<JsContextPromise<typename Resolver::Value>>(std::move(promise)),
              context,
              nextState);
          context->runLifecycleOperation(operation, std::move(resolver));
        });
  }

  std::shared_ptr<BaseAudioContext> context_;
  std::shared_ptr<PromiseVendor> promiseVendor_;

  std::shared_ptr<AudioDestinationNodeHostObject> destination_;
  std::shared_ptr<AudioListenerHostObject> listener_;
};
} // namespace audioapi
