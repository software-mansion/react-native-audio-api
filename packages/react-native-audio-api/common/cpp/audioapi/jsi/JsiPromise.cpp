#include <audioapi/jsi/JsiPromise.h>

#ifdef ANDROID
#include <fbjni/fbjni.h>
#endif

#include <memory>
#include <string>
#include <utility>

namespace audioapi {

using namespace facebook;

Promise::Promise(
    jsi::Runtime &runtime,
    std::shared_ptr<react::CallInvoker> &&callInvoker,
    jsi::Function &&resolve,
    jsi::Function &&reject)
    : inner_(
          std::make_shared<Inner>(Inner{
              .callInvoker = std::move(callInvoker),
              .resolve = RuntimeBound<jsi::Function>(runtime, std::move(resolve)),
              .reject = RuntimeBound<jsi::Function>(runtime, std::move(reject))})) {}

void Promise::resolve(const std::function<jsi::Value(jsi::Runtime &)> &&resolver) const {
  auto inner = inner_;
  inner->callInvoker->invokeAsync([inner, resolver](jsi::Runtime &runtime) -> void {
    if (auto *resolve = inner->resolve.get()) {
      resolve->call(runtime, resolver(runtime));
    }
  });
}

void Promise::reject(const std::string &errorMessage) const {
  auto inner = inner_;
  inner->callInvoker->invokeAsync([inner, errorMessage](jsi::Runtime &runtime) -> void {
    if (auto *reject = inner->reject.get()) {
      auto error = jsi::JSError(runtime, errorMessage);
      reject->call(runtime, error.value());
    }
  });
}

jsi::Value PromiseVendor::createAsyncPromise(std::function<PromiseResolver()> &&function) {
  auto &runtime = *runtime_;
  auto callInvoker = callInvoker_;
  auto executor = executor_;
  auto promiseCtor = runtime.global().getPropertyAsFunction(runtime, "Promise");
  auto promiseLambda = [executor = std::move(executor),
                        callInvoker = std::move(callInvoker),
                        function = std::move(function)](
                           jsi::Runtime &runtime,
                           const jsi::Value &thisValue,
                           const jsi::Value *arguments,
                           size_t count) mutable -> jsi::Value {
    RuntimeBound<jsi::Function> resolve(
        runtime, arguments[0].asObject(runtime).asFunction(runtime));
    RuntimeBound<jsi::Function> reject(runtime, arguments[1].asObject(runtime).asFunction(runtime));

    executor->schedule([callInvoker = std::move(callInvoker),
                        function = std::move(function),
                        resolve = std::move(resolve),
                        reject = std::move(reject)]() mutable {
      PromiseVendor::asyncPromiseJob(callInvoker, function, std::move(resolve), std::move(reject));
    });
    return jsi::Value::undefined();
  };
  auto promiseFunction = jsi::Function::createFromHostFunction(
      runtime, jsi::PropNameID::forUtf8(runtime, "asyncPromise"), 2, std::move(promiseLambda));
  return promiseCtor.callAsConstructor(runtime, std::move(promiseFunction));
}

jsi::Value PromiseVendor::createAsyncPromise(std::function<void(Promise &&)> &&function) {
  auto &runtime = *runtime_;
  auto callInvoker = callInvoker_;
  auto executor = executor_;
  auto promiseCtor = runtime.global().getPropertyAsFunction(runtime, "Promise");
  auto promiseLambda = [executor = std::move(executor),
                        callInvoker = std::move(callInvoker),
                        function = std::move(function)](
                           jsi::Runtime &runtime,
                           const jsi::Value &thisValue,
                           const jsi::Value *arguments,
                           size_t count) mutable -> jsi::Value {
    auto resolveLocal = arguments[0].asObject(runtime).asFunction(runtime);
    auto rejectLocal = arguments[1].asObject(runtime).asFunction(runtime);

    Promise promise(
        runtime, std::move(callInvoker), std::move(resolveLocal), std::move(rejectLocal));

    executor->schedule([function = std::move(function), promise = std::move(promise)]() mutable {
#ifdef ANDROID
      facebook::jni::ThreadScope::WithClassLoader([&]() { function(std::move(promise)); });
#else
      function(std::move(promise));
#endif
    });

    return jsi::Value::undefined();
  };
  auto promiseFunction = jsi::Function::createFromHostFunction(
      runtime, jsi::PropNameID::forUtf8(runtime, "asyncPromise"), 2, std::move(promiseLambda));
  return promiseCtor.callAsConstructor(runtime, std::move(promiseFunction));
}

jsi::Value PromiseVendor::createPromise(std::function<void(Promise &&)> &&function) {
  auto &runtime = *runtime_;
  auto callInvoker = callInvoker_;
  auto promiseCtor = runtime.global().getPropertyAsFunction(runtime, "Promise");
  auto promiseLambda = [callInvoker = std::move(callInvoker), function = std::move(function)](
                           jsi::Runtime &runtime,
                           const jsi::Value &thisValue,
                           const jsi::Value *arguments,
                           size_t count) mutable -> jsi::Value {
    auto resolveLocal = arguments[0].asObject(runtime).asFunction(runtime);
    auto rejectLocal = arguments[1].asObject(runtime).asFunction(runtime);

    Promise promise(
        runtime, std::move(callInvoker), std::move(resolveLocal), std::move(rejectLocal));
    function(std::move(promise));
    return jsi::Value::undefined();
  };
  auto promiseFunction = jsi::Function::createFromHostFunction(
      runtime, jsi::PropNameID::forUtf8(runtime, "promise"), 2, std::move(promiseLambda));
  return promiseCtor.callAsConstructor(runtime, std::move(promiseFunction));
}

void PromiseVendor::asyncPromiseJob(
    const std::shared_ptr<react::CallInvoker> &callInvoker,
    const std::function<PromiseResolver()> &function,
    RuntimeBound<jsi::Function> &&resolve,
    RuntimeBound<jsi::Function> &&reject) {
  PromiseResolver resolver;
#ifdef ANDROID
  // Background threads are not JNI-attached and lack the app class loader,
  // which breaks fbjni lookups (e.g. NativeFileInfo during recorder start).
  facebook::jni::ThreadScope::WithClassLoader([&]() { resolver = function(); });
#else
  resolver = function();
#endif
  callInvoker->invokeAsync(
      [resolver = std::move(resolver), resolve = std::move(resolve), reject = std::move(reject)](
          jsi::Runtime &runtime) -> void {
        auto *resolveFunction = resolve.get();
        auto *rejectFunction = reject.get();
        if (resolveFunction == nullptr || rejectFunction == nullptr) {
          return;
        }
        auto result = resolver(runtime);
        if (std::holds_alternative<jsi::Value>(result)) {
          resolveFunction->call(runtime, std::get<jsi::Value>(result));
        } else {
          auto error = jsi::JSError(runtime, std::get<std::string>(result));
          rejectFunction->call(runtime, error.value());
        }
      });
}

} // namespace audioapi
