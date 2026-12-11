#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/types/ContextState.h>
#include <audioapi/utils/Result.hpp>

#include <concepts>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

/// A context lifecycle promise as the host holds it (a JS promise for the JSI layer).
/// @tparam Value What the promise resolves with.
template <typename Value>
class ContextPromise {
 public:
  virtual ~ContextPromise() = default;

  /// Resolves with @p value. @p beforeResolve runs on the JS thread right before the promise
  /// resolves, in the same task, so no reaction to the promise can run before it.
  virtual void resolve(Value value, std::function<void()> beforeResolve) = 0;
  virtual void reject(const std::string &message) = 0;
};

/// Settles one context lifecycle promise (resume / suspend / close / startRendering).
/// A resolve moves the context to the state the resolver was made for, publishes that state in
/// the task that resolves the promise, then fires `statechange`. A reject only rejects the
/// promise.
/// @tparam ResolvedValue What the promise resolves with: `NoneType` (`ContextStateResolver`) or
/// the rendered buffer (`ContextRenderResolver`).
template <typename ResolvedValue>
class ContextPromiseResolver {
 public:
  using Value = ResolvedValue;

  ContextPromiseResolver(
      std::unique_ptr<ContextPromise<Value>> promise,
      std::shared_ptr<BaseAudioContext> context,
      ContextState nextState)
      : promise_(std::move(promise)), context_(std::move(context)), nextState_(nextState) {}

  void resolve(Value value) const {
    // Spec: update the state attribute in the same follow-up task that resolves the promise
    // (before statechange reactions).
    context_->setState(nextState_);
    promise_->resolve(std::move(value), [context = context_, nextState = nextState_] {
      context->setPublishedState(nextState);
    });
    // Behind the resolve enqueue; the TS layer orders the offline `complete` event after this
    // statechange lands.
    context_->dispatchStateChange(nextState_);
  }

  void resolve() const
    requires std::same_as<Value, NoneType>
  {
    resolve(None);
  }

  void reject(const std::string &message) const {
    promise_->reject(message);
  }

 private:
  std::unique_ptr<ContextPromise<Value>> promise_;
  std::shared_ptr<BaseAudioContext> context_;
  ContextState nextState_;
};

} // namespace audioapi
