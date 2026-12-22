#include <audioapi/jsi/utils/JsiPromise.h>

#ifdef ANDROID
#include <fbjni/fbjni.h>
#endif

#include <memory>
#include <string>
#include <utility>

namespace audioapi {

using namespace facebook;

JsPromiseSettler::JsPromiseSettler(
    jsi::Runtime &runtime,
    std::shared_ptr<JsEventLoop> &&eventLoop,
    jsi::Function &&resolve,
    jsi::Function &&reject)
    : inner_(
          std::make_shared<Inner>(Inner{
              .eventLoop = std::move(eventLoop),
              .resolve = RuntimeBound<jsi::Function>(runtime, std::move(resolve)),
              .reject = RuntimeBound<jsi::Function>(runtime, std::move(reject))})) {}

void JsPromiseSettler::resolve(std::function<jsi::Value(jsi::Runtime &)> makeValue) const {
  auto inner = inner_;
  inner->eventLoop->dispatchWork([inner, makeValue = std::move(makeValue)](jsi::Runtime &runtime) {
    if (auto *resolve = inner->resolve.get()) {
      resolve->call(runtime, makeValue(runtime));
    }
  });
}

void JsPromiseSettler::reject(std::string errorMessage) const {
  auto inner = inner_;
  inner->eventLoop->dispatchWork(
      [inner, errorMessage = std::move(errorMessage)](jsi::Runtime &runtime) {
        if (auto *reject = inner->reject.get()) {
          auto error = jsi::JSError(runtime, errorMessage);
          reject->call(runtime, error.value());
        }
      });
}

jsi::Value PromiseVendor::runAsync(std::function<void(JsPromiseSettler)> &&function) {
  auto &runtime = *runtime_;
  auto executor = executor_;
  auto promiseCtor = runtime.global().getPropertyAsFunction(runtime, "Promise");
  auto promiseLambda =
      [executor = std::move(executor), eventLoop = eventLoop_, function = std::move(function)](
          jsi::Runtime &runtime,
          const jsi::Value &thisValue,
          const jsi::Value *arguments,
          size_t count) mutable -> jsi::Value {
    auto resolveLocal = arguments[0].asObject(runtime).asFunction(runtime);
    auto rejectLocal = arguments[1].asObject(runtime).asFunction(runtime);

    JsPromiseSettler settler(
        runtime, std::move(eventLoop), std::move(resolveLocal), std::move(rejectLocal));

    executor->schedule([function = std::move(function), settler = std::move(settler)]() mutable {
#ifdef ANDROID
      facebook::jni::ThreadScope::WithClassLoader([&] { function(std::move(settler)); });
#else
      function(std::move(settler));
#endif
    });

    return jsi::Value::undefined();
  };
  auto promiseFunction = jsi::Function::createFromHostFunction(
      runtime, jsi::PropNameID::forUtf8(runtime, "asyncPromise"), 2, std::move(promiseLambda));
  return promiseCtor.callAsConstructor(runtime, std::move(promiseFunction));
}

} // namespace audioapi
