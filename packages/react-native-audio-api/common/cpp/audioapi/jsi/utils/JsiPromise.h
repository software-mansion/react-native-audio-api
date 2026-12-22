#pragma once

#include <audioapi/jsi/events/JsEventLoop.h>
#include <audioapi/jsi/utils/JsiUtils.h>
#include <audioapi/jsi/utils/RuntimeBound.h>
#include <audioapi/utils/Result.hpp>
#include <audioapi/utils/concurrency/ITaskExecutor.h>
#include <audioapi/utils/concurrency/PooledTaskExecutor.hpp>
#include <jsi/jsi.h>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace audioapi {

using namespace facebook;

/// Settles one JS promise, now or later, from any thread. It is the C++ end of the promise, not the
/// promise itself: JS holds that one.
///
/// Its resolve and reject functions are `RuntimeBound`: a settling task that the JS-thread invoker
/// drops at a runtime teardown is destroyed whenever and wherever its owner gets to it, and must not
/// destroy a `jsi::Function` of a runtime that is gone.
class JsPromiseSettler {
  struct Inner {
    std::shared_ptr<JsEventLoop> eventLoop;
    RuntimeBound<jsi::Function> resolve;
    RuntimeBound<jsi::Function> reject;
  };

 public:
  /// @note JS thread only.
  JsPromiseSettler(
      jsi::Runtime &runtime,
      std::shared_ptr<JsEventLoop> &&eventLoop,
      jsi::Function &&resolve,
      jsi::Function &&reject);

  void resolve(std::function<jsi::Value(jsi::Runtime &)> makeValue) const;
  void reject(std::string errorMessage) const;

 private:
  std::shared_ptr<Inner> inner_;
};

/// A `runAsync` body whose returned `Result` settles the promise.
template <typename Body>
concept SettlingBody = requires(std::decay_t<Body> &body) {
  { body() } -> ResultConcept;
};

class PromiseVendor {
 public:
  /// @brief Vendor whose `runAsync` bodies run on a multi-worker pool.
  PromiseVendor(jsi::Runtime *runtime, const std::shared_ptr<JsEventLoop> &eventLoop)
      : PromiseVendor(runtime, eventLoop, std::make_shared<PooledTaskExecutor>()) {}

  /// @param executor Runs `runAsync` bodies. A `SerialTaskExecutor` makes the vendor
  /// a lane: bodies run in the order the promises were created.
  PromiseVendor(
      jsi::Runtime *runtime,
      const std::shared_ptr<JsEventLoop> &eventLoop,
      std::shared_ptr<ITaskExecutor> executor)
      : runtime_(runtime), eventLoop_(eventLoop), executor_(std::move(executor)) {}

  /// @brief Runs @p body on the executor and returns the JS promise that its result settles.
  /// An Err rejects with its message; an Ok resolves with its value as `jsiutils::toJsiValue`
  /// converts it on the JS thread, so every Ok type needs an overload in `JsiUtils.h`.
  /// @note On Android the executor's threads are not attached to the JVM: code that calls Java
  /// attaches itself, as `NativeInputRouting` does.
  template <SettlingBody Body>
  jsi::Value runAsync(Body &&body) {
    return runAsync([body = std::forward<Body>(body)](const JsPromiseSettler &settler) mutable {
      auto result = body();
      if (result.is_err()) {
        settler.reject(std::move(result).unwrap_err());
        return;
      }
      settler.resolve([value = std::move(result).unwrap()](jsi::Runtime &runtime) {
        return jsiutils::toJsiValue(runtime, value);
      });
    });
  }

  /// @brief Runs @p function on the executor with the settler of the returned promise. It settles
  /// it now or keeps it for later (the context lifecycle keeps it until the state change happens).
  /// @note JS thread only: it builds the JS promise.
  jsi::Value runAsync(std::function<void(JsPromiseSettler)> &&function);

 private:
  jsi::Runtime *runtime_;
  std::shared_ptr<JsEventLoop> eventLoop_;
  std::shared_ptr<ITaskExecutor> executor_;
};

} // namespace audioapi
