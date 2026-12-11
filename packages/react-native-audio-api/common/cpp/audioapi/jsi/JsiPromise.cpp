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
    std::shared_ptr<JsThreadInvoker> &&jsInvoker,
    jsi::Function &&resolve,
    jsi::Function &&reject)
    : inner_(
          std::make_shared<Inner>(Inner{
              .jsInvoker = std::move(jsInvoker),
              .resolve = RuntimeBound<jsi::Function>(runtime, std::move(resolve)),
              .reject = RuntimeBound<jsi::Function>(runtime, std::move(reject))})) {}

void Promise::resolve(std::function<jsi::Value(jsi::Runtime &)> resolver) const {
  auto inner = inner_;
  inner->jsInvoker->invokeAsync(
      [inner, resolver = std::move(resolver)](jsi::Runtime &runtime) -> void {
        if (auto *resolve = inner->resolve.get()) {
          resolve->call(runtime, resolver(runtime));
        }
      });
}

void Promise::reject(const std::string &errorMessage) const {
  auto inner = inner_;
  inner->jsInvoker->invokeAsync([inner, errorMessage](jsi::Runtime &runtime) -> void {
    if (auto *reject = inner->reject.get()) {
      auto error = jsi::JSError(runtime, errorMessage);
      reject->call(runtime, error.value());
    }
  });
}

jsi::Value PromiseVendor::createAsyncPromise(std::function<void(Promise &&)> &&function) {
  auto &runtime = *runtime_;
  auto jsInvoker = jsInvoker_;
  auto executor = executor_;
  auto promiseCtor = runtime.global().getPropertyAsFunction(runtime, "Promise");
  auto promiseLambda = [executor = std::move(executor),
                        jsInvoker = std::move(jsInvoker),
                        function = std::move(function)](
                           jsi::Runtime &runtime,
                           const jsi::Value &thisValue,
                           const jsi::Value *arguments,
                           size_t count) mutable -> jsi::Value {
    auto resolveLocal = arguments[0].asObject(runtime).asFunction(runtime);
    auto rejectLocal = arguments[1].asObject(runtime).asFunction(runtime);

    Promise promise(runtime, std::move(jsInvoker), std::move(resolveLocal), std::move(rejectLocal));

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

} // namespace audioapi
