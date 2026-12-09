#pragma once

#include <audioapi/jsi/JsThreadInvoker.h>
#include <audioapi/jsi/RuntimeBound.h>
#include <audioapi/utils/ITaskExecutor.h>
#include <audioapi/utils/PooledTaskExecutor.hpp>
#include <jsi/jsi.h>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <variant>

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
  /// @param errorBuilder Builds the rejection value on the JS thread, for an error that carries
  /// more than a message.
  void reject(std::function<jsi::Value(jsi::Runtime &)> &&errorBuilder) const;

 private:
  std::shared_ptr<Inner> inner_;
};

using PromiseResolver = std::function<std::variant<jsi::Value, std::string>(jsi::Runtime &)>;

inline PromiseResolver rejectWith(std::string message) {
  return [message = std::move(message)](jsi::Runtime &) -> std::variant<jsi::Value, std::string> {
    return message;
  };
}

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

  /// @brief Creates an asynchronous promise.
  /// @param function The function to execute asynchronously. It should return either a jsi::Value on success or a std::string error message on failure.
  /// @return The created promise.
  /// @note The function is executed on a different thread, and the promise is resolved or rejected based on the function's outcome.
  /// @note IMPORTANT: This function is not thread-safe and should be called from a single thread only. (comes from underlying ThreadPool implementation)
  /// @example
  /// ```cpp
  /// auto promise = promiseVendor_->createAsyncPromise(
  ///     []() -> PromiseResolver {
  ///    // Simulate some heavy work on a background thread
  ///    std::this_thread::sleep_for(std::chrono::seconds(2));
  ///    return [](jsi::Runtime &rt) -> std::variant<jsi::Value, std::string> {
  ///      // Prepare and return the result on javascript thread
  ///      return jsi::String::createFromUtf8(rt, "Promise resolved successfully!");
  ///    };
  ///  }
  /// );
  ///
  /// return promise;
  jsi::Value createAsyncPromise(std::function<PromiseResolver()> &&function);

  /// @brief Creates an asynchronous promise.
  /// @param function The function to execute asynchronously. It receives a Promise object to resolve or reject the promise.
  /// @return The created promise.
  /// @note The function is executed on a different thread, the promise should be resolved or rejected using the provided Promise object.
  /// @note IMPORTANT: This function is not thread-safe and should be called from a single thread only. (comes from underlying ThreadPool implementation)
  jsi::Value createAsyncPromise(std::function<void(Promise &&)> &&function);

  /// @brief Creates a promise and runs `function` synchronously on the calling thread.
  /// @param function Receives a Promise to resolve/reject later (e.g. after an
  /// audio-thread control message). Unlike `createAsyncPromise`, this does not
  /// hop to the promise-vendor thread pool — use it when the caller must remain
  /// the SPSC producer (JS thread) for `scheduleAudioEvent`.
  jsi::Value createPromise(std::function<void(Promise &&)> &&function);

 private:
  jsi::Runtime *runtime_;
  std::shared_ptr<JsThreadInvoker> jsInvoker_;
  std::shared_ptr<ITaskExecutor> executor_;

  static void asyncPromiseJob(
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      const std::function<PromiseResolver()> &function,
      RuntimeBound<jsi::Function> &&resolve,
      RuntimeBound<jsi::Function> &&reject);
};

} // namespace audioapi
