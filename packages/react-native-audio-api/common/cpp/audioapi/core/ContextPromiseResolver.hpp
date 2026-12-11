#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/types/ContextState.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/Result.hpp>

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
/// promise. Subclasses fix what the promise resolves with.
template <typename ResolvedValue>
class ContextPromiseResolver {
 public:
  using Value = ResolvedValue;

  ContextPromiseResolver(
      std::unique_ptr<ContextPromise<Value>> promise,
      std::shared_ptr<BaseAudioContext> context,
      ContextState nextState)
      : promise_(std::move(promise)), context_(std::move(context)), nextState_(nextState) {}

  void reject(const std::string &message) const {
    promise_->reject(message);
  }

 protected:
  void settle(Value value) const {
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

 private:
  std::unique_ptr<ContextPromise<Value>> promise_;
  std::shared_ptr<BaseAudioContext> context_;
  ContextState nextState_;
};

/// Resolves with nothing (`undefined` in JS): resume / suspend / close.
class ContextStateResolver final : public ContextPromiseResolver<NoneType> {
 public:
  using ContextPromiseResolver::ContextPromiseResolver;

  void resolve() const {
    settle(None);
  }
};

/// Resolves with the rendered buffer: offline `startRendering`.
class ContextRenderResolver final : public ContextPromiseResolver<std::shared_ptr<AudioBuffer>> {
 public:
  using ContextPromiseResolver::ContextPromiseResolver;

  void resolve(const std::shared_ptr<AudioBuffer> &buffer) const {
    settle(buffer);
  }
};

} // namespace audioapi
