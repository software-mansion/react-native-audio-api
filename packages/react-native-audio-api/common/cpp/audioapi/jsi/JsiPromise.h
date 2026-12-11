#pragma once

#include <audioapi/jsi/JsThreadInvoker.h>
#include <audioapi/jsi/JsiUtils.h>
#include <audioapi/jsi/RuntimeBound.h>
#include <audioapi/utils/ITaskExecutor.h>
#include <audioapi/utils/PooledTaskExecutor.hpp>
#include <audioapi/utils/Result.hpp>
#include <jsi/jsi.h>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace audioapi {

using namespace facebook;

/// A JS promise that C++ settles later, from any thread.
///
/// Its resolve and reject functions are `RuntimeBound`: a settling task that the JS-thread invoker
/// drops at a runtime teardown is destroyed whenever and wherever its owner gets to it, and must not
/// destroy a `jsi::Function` of a runtime that is gone.
class Promise {
  struct Inner {
    std::shared_ptr<JsThreadInvoker> jsInvoker;
    RuntimeBound<jsi::Function> resolve;
    RuntimeBound<jsi::Function> reject;
  };

 public:
  /// @note JS thread only.
  Promise(
      jsi::Runtime &runtime,
      std::shared_ptr<JsThreadInvoker> &&jsInvoker,
      jsi::Function &&resolve,
      jsi::Function &&reject);

  Promise(const Promise &other) = default;
  Promise(Promise &&other) noexcept = default;
  Promise &operator=(Promise &&other) noexcept = default;

  void resolve(const std::function<jsi::Value(jsi::Runtime &)> &&resolver) const;
  void reject(const std::string &errorMessage) const;

 private:
  std::shared_ptr<Inner> inner_;
};

/// A `createAsyncPromise` body whose return value settles the promise: a `Result`, or nothing.
template <typename Body>
concept SettlingBody = std::invocable<std::decay_t<Body> &> &&
    (IsResult<std::invoke_result_t<std::decay_t<Body> &>> ||
     std::is_void_v<std::invoke_result_t<std::decay_t<Body> &>>);

class PromiseVendor {
 public:
  /// @brief Vendor whose `createAsyncPromise` bodies run on a multi-worker pool.
  PromiseVendor(jsi::Runtime *runtime, const std::shared_ptr<JsThreadInvoker> &jsInvoker)
      : PromiseVendor(runtime, jsInvoker, std::make_shared<PooledTaskExecutor>()) {}

  /// @param executor Runs `createAsyncPromise` bodies. A `SerialTaskExecutor` makes the vendor
  /// a lane: bodies run in the order the promises were created.
  PromiseVendor(
      jsi::Runtime *runtime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      std::shared_ptr<ITaskExecutor> executor)
      : runtime_(runtime), jsInvoker_(jsInvoker), executor_(std::move(executor)) {}

  /// @brief Runs @p body on the executor and settles the promise with what it returns.
  /// An Err rejects with its message; an Ok resolves with its value as `toJsiValue` converts it on
  /// the JS thread (found by ADL too, so a type's conversion may live next to its HostObject);
  /// `void` resolves with `undefined`.
  template <SettlingBody Body>
  jsi::Value createAsyncPromise(Body &&body) {
    return createAsyncPromise([body = std::forward<Body>(body)](Promise &&promise) mutable {
      if constexpr (std::is_void_v<decltype(body())>) {
        body();
        promise.resolve([](jsi::Runtime &) { return jsi::Value::undefined(); });
      } else {
        auto result = body();
        if (result.is_err()) {
          promise.reject(std::move(result).unwrap_err());
          return;
        }
        promise.resolve([value = std::move(result).unwrap()](jsi::Runtime &runtime) {
          using jsiutils::toJsiValue;
          return toJsiValue(runtime, value);
        });
      }
    });
  }

  /// @brief Creates an asynchronous promise.
  /// @param function The function to execute asynchronously. It receives a Promise object to resolve or reject the promise.
  /// @return The created promise.
  /// @note The function is executed on a different thread, the promise should be resolved or rejected using the provided Promise object.
  /// @note IMPORTANT: This function is not thread-safe and should be called from a single thread only. (comes from underlying ThreadPool implementation)
  jsi::Value createAsyncPromise(std::function<void(Promise &&)> &&function);

 private:
  jsi::Runtime *runtime_;
  std::shared_ptr<JsThreadInvoker> jsInvoker_;
  std::shared_ptr<ITaskExecutor> executor_;
};

} // namespace audioapi
