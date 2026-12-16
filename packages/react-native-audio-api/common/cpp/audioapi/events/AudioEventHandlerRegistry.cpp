#include <audioapi/events/AudioEventHandlerRegistry.h>
#include <cstdio>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace audioapi {

AudioEventHandlerRegistry::AudioEventHandlerRegistry(
    const std::shared_ptr<JsCallInvoker> &jsInvoker)
    : jsInvoker_(jsInvoker), dispatchQueue_(kDispatchCapacity) {
  // Dispatch worker: wait for an item, then send whatever is queued to the JS thread.
  workerThread_ = std::thread([this] {
    while (true) {
      itemsAvailable_.wait();
      if (isExiting_.load(std::memory_order_acquire)) {
        break;
      }

      std::scoped_lock lock(sendMutex_);
      sendQueuedAudioEvents();
    }
  });
}

AudioEventHandlerRegistry::~AudioEventHandlerRegistry() {
  isExiting_.store(true, std::memory_order_release);
  itemsAvailable_.signal(); // wake the worker so it observes isExiting_
  if (workerThread_.joinable()) {
    workerThread_.join();
  }
  std::scoped_lock lock(eventHandlersMutex_);
  eventHandlers_.clear();
}

uint64_t AudioEventHandlerRegistry::registerHandler(
    AudioEvent eventName,
    RuntimeBound<jsi::Function> handler) {
  auto listenerId = listenerIdCounter_.fetch_add(1, std::memory_order_relaxed);
  std::scoped_lock lock(eventHandlersMutex_);
  eventHandlers_[eventName].insert_or_assign(listenerId, std::move(handler));
  return listenerId;
}

void AudioEventHandlerRegistry::unregisterHandler(AudioEvent eventName, uint64_t listenerId) {
  if (listenerId == 0) {
    return;
  }
  std::scoped_lock lock(eventHandlersMutex_);
  this->eventHandlers_[eventName].erase(listenerId);
}

bool AudioEventHandlerRegistry::dispatchEvent(
    AudioEvent eventName,
    uint64_t listenerId,
    AudioEventPayload &&payload) noexcept {
  invokeAsync(toJsCall(
      DispatchEvent{.event = eventName, .listenerId = listenerId, .payload = std::move(payload)}));
  return true;
}

std::shared_ptr<AudioEventProducer> AudioEventHandlerRegistry::createAudioEventProducer() {
  return std::make_shared<AudioEventProducer>(dispatchQueue_);
}

bool AudioEventHandlerRegistry::dispatchEventFromAudioThread(
    AudioEventProducer &producer,
    AudioEvent eventName,
    uint64_t listenerId,
    AudioEventPayload &&payload) noexcept {
  auto &token = producer.token();
  if (!token.has_value()) {
    return false;
  }
  if (!dispatchQueue_.try_enqueue(
          *token,
          DispatchEvent{
              .event = eventName, .listenerId = listenerId, .payload = std::move(payload)})) {
    return false;
  }
  itemsAvailable_.signal();
  return true;
}

void AudioEventHandlerRegistry::invokeAsync(JsCall &&call) noexcept {
  std::scoped_lock lock(sendMutex_);
  sendQueuedAudioEvents();
  jsInvoker_->invokeAsync(std::move(call));
}

void AudioEventHandlerRegistry::sendQueuedAudioEvents() noexcept {
  DispatchEvent item;
  while (dispatchQueue_.try_dequeue(item)) {
    jsInvoker_->invokeAsync(toJsCall(std::move(item)));
  }
}

JsCall AudioEventHandlerRegistry::toJsCall(DispatchEvent &&item) noexcept {
  return [weak = weak_from_this(), item = std::move(item)](jsi::Runtime &runtime) {
    if (auto self = weak.lock()) {
      self->handleEventOnJSThread(runtime, item.event, item.listenerId, item.payload);
    }
  };
}

void AudioEventHandlerRegistry::handleEventOnJSThread(
    jsi::Runtime &runtime,
    AudioEvent eventName,
    uint64_t listenerId,
    const AudioEventPayload &payload) {

  // Collect the matching handlers under the lock, then release it before
  // invoking. invokeHandler() calls into JS, which may re-enter
  // register/unregister; holding the lock across that would deadlock.
  std::vector<RuntimeBound<jsi::Function>> handlers;
  {
    std::scoped_lock lock(eventHandlersMutex_);
    auto it = eventHandlers_.find(eventName);
    if (it == eventHandlers_.end()) {
      return;
    }

    if (listenerId == kBroadcastListenerId) {
      handlers.reserve(it->second.size());
      for (const auto &pair : it->second) {
        handlers.push_back(pair.second);
      }
    } else {
      auto handlerIt = it->second.find(listenerId);
      if (handlerIt != it->second.end()) {
        handlers.push_back(handlerIt->second);
      }
    }
  }

  for (const auto &handler : handlers) {
    invokeHandler(runtime, handler, payload);
  }
}

void AudioEventHandlerRegistry::invokeHandler(
    jsi::Runtime &runtime,
    const RuntimeBound<jsi::Function> &handler,
    const AudioEventPayload &payload) {
  auto *function = handler.get();
  if (function == nullptr || !function->isFunction(runtime)) {
    return;
  }
  try {
    auto eventObject =
        std::visit([&runtime](auto &&p) -> jsi::Object { return p.toJsiObject(runtime); }, payload);
    function->call(runtime, eventObject);
  } catch (const jsi::JSError &) {
    fprintf(stderr, "JSError while invoking audio event handler\n");
  } catch (const std::exception &e) {
    fprintf(stderr, "Exception while invoking audio event handler: %s\n", e.what());
  } catch (...) {
    fprintf(stderr, "Unknown exception while invoking audio event handler\n");
  }
}

} // namespace audioapi
