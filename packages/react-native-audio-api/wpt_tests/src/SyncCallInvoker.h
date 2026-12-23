#pragma once

#include <audioapi/jsi/events/JsEventLoop.h>
#include <audioapi/utils/Macros.h>
#include <node_api.h>

#include <atomic>

namespace rnaudioapi::node {

class SyncCallInvoker final : public audioapi::JsInvoker {
 public:
  SyncCallInvoker();
  ~SyncCallInvoker() override;
  DELETE_COPY_AND_MOVE(SyncCallInvoker);

  void initialize(napi_env env);
  /// @param runtime nullptr detaches the invoker before its runtime is destroyed: pending promises
  /// keep the event loop and its invoker alive past that, so work queued then or later is dropped.
  void setRuntime(facebook::jsi::Runtime *runtime);

  void invokeAsync(Work &&work) noexcept override;

 private:
  static void onMainThread(napi_env env, napi_value jsCallback, void *context, void *data);

  napi_env env_{nullptr};
  napi_threadsafe_function tsfn_{nullptr};
  // Read by every thread that queues work, cleared on the JS thread at teardown.
  std::atomic<facebook::jsi::Runtime *> runtime_{nullptr};
};

} // namespace rnaudioapi::node
