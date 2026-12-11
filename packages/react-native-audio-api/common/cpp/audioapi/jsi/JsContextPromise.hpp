#pragma once

#include <audioapi/core/ContextPromiseResolver.hpp>
#include <audioapi/jsi/JsiPromise.h>
#include <audioapi/jsi/JsiUtils.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/Result.hpp>

#include <jsi/jsi.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

/// A context lifecycle promise backed by a JS promise: resolves with `undefined`, or with the
/// rendered buffer as a JS `AudioBuffer`.
template <typename Value>
class JsContextPromise final : public ContextPromise<Value> {
 public:
  explicit JsContextPromise(Promise &&promise) : promise_(std::move(promise)) {}

  void resolve(Value value, std::function<void()> beforeResolve) override {
    promise_.resolve([value = std::move(value),
                      beforeResolve = std::move(beforeResolve)](jsi::Runtime &runtime) {
      beforeResolve();
      return jsiutils::toJsiValue(runtime, value);
    });
  }

  void reject(const std::string &message) override {
    promise_.reject(message);
  }

 private:
  Promise promise_;
};

} // namespace audioapi
