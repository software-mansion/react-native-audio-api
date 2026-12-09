#include "SyncCallInvoker.h"

#include <utility>

namespace rnaudioapi::node {

namespace {

napi_value noopDispatch(napi_env env, napi_callback_info /* info */) {
  napi_value undefined;
  napi_get_undefined(env, &undefined);
  return undefined;
}

} // namespace

SyncCallInvoker::SyncCallInvoker() = default;

SyncCallInvoker::~SyncCallInvoker() {
  if (tsfn_ != nullptr) {
    napi_release_threadsafe_function(tsfn_, napi_tsfn_release);
    tsfn_ = nullptr;
  }
}

void SyncCallInvoker::initialize(napi_env env) {
  env_ = env;

  napi_value resourceName;
  napi_create_string_utf8(env, "SyncCallInvoker", NAPI_AUTO_LENGTH, &resourceName);

  napi_value noopCallback;
  napi_create_function(
      env, "syncCallInvokerDispatch", NAPI_AUTO_LENGTH, noopDispatch, nullptr, &noopCallback);

  napi_create_threadsafe_function(
      env,
      noopCallback,
      nullptr,
      resourceName,
      0,
      1,
      this,
      nullptr,
      this,
      SyncCallInvoker::onMainThread,
      &tsfn_);
}

void SyncCallInvoker::setRuntime(facebook::jsi::Runtime *runtime) {
  runtime_.store(runtime, std::memory_order_release);
}

void SyncCallInvoker::onMainThread(
    napi_env env,
    napi_value /* jsCallback */,
    void *context,
    void *data) {
  auto *work = static_cast<audioapi::JsThreadWork *>(data);
  // A null env means the thread-safe function is being torn down, so only the queued work is left
  // to free: the invoker that queued it may already be destroyed.
  if (env == nullptr || work == nullptr) {
    delete work;
    return;
  }
  auto *runtime = static_cast<SyncCallInvoker *>(context)->runtime_.load(std::memory_order_acquire);
  if (runtime != nullptr) {
    (*work)(*runtime);
  }
  delete work;
}

void SyncCallInvoker::invokeAsync(audioapi::JsThreadWork &&work) noexcept {
  auto *runtime = runtime_.load(std::memory_order_acquire);
  if (runtime == nullptr) {
    return;
  }

  // Before initialize() only the main thread exists; run inline.
  if (tsfn_ == nullptr) {
    work(*runtime);
    return;
  }

  // Always queue — even from the JS thread. Running main-thread posts inline
  // let them jump ahead of audio-thread posts already sitting in the queue, so
  // promise-resolution order depended on which thread happened to enqueue
  // first (the suspend-after-construct WPT flake). One queue gives one FIFO
  // order, matching React Native's CallInvoker contract that invokeAsync never
  // executes synchronously.
  auto *queued = new audioapi::JsThreadWork(std::move(work));
  napi_call_threadsafe_function(tsfn_, queued, napi_tsfn_blocking);
}

} // namespace rnaudioapi::node
