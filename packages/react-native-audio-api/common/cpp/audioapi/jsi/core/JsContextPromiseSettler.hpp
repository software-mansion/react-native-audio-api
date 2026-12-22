#pragma once

#include <audioapi/core/ContextPromiseResolver.hpp>
#include <audioapi/jsi/utils/JsiPromise.h>
#include <audioapi/jsi/utils/JsiUtils.h>

#include <functional>
#include <string>
#include <utility>

namespace audioapi {

/// Settles a context lifecycle promise that is a JS promise: resolves with `undefined`, or with the
/// rendered buffer as a JS `AudioBuffer`.
template <typename Value>
class JsContextPromiseSettler final : public ContextPromiseSettler<Value> {
 public:
  explicit JsContextPromiseSettler(JsPromiseSettler &&settler) : settler_(std::move(settler)) {}

  void resolve(Value value, std::function<void()> beforeResolve) override {
    settler_.resolve([value = std::move(value),
                      beforeResolve = std::move(beforeResolve)](jsi::Runtime &runtime) {
      beforeResolve();
      return jsiutils::toJsiValue(runtime, value);
    });
  }

  void reject(std::string message) override {
    settler_.reject(std::move(message));
  }

 private:
  JsPromiseSettler settler_;
};

} // namespace audioapi
