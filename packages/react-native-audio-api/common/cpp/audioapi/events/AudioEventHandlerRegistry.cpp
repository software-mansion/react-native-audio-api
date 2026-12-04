#include <audioapi/events/AudioEventHandlerRegistry.h>
#include <cstdio>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace audioapi {

AudioEventHandlerRegistry::AudioEventHandlerRegistry(
    const std::shared_ptr<react::CallInvoker> &callInvoker)
    : callInvoker_(callInvoker),
      dispatchQueue_(kDispatchCapacity),
      nonAudioProducer_(dispatchQueue_) {
  // Dispatch worker: wait for an item, dequeue it, then hop to the JS thread.
  workerThread_ = std::thread([this] {
    while (true) {
      itemsAvailable_.wait();
      if (isExiting_.load(std::memory_order_acquire)) {
        break;
      }

      DispatchEvent item;
      if (!dispatchQueue_.try_dequeue(item) || isInvalidated_.load(std::memory_order_acquire)) {
        continue;
      }

      auto weak = weak_from_this();
      callInvoker_->invokeAsync([weak, capturedItem = std::move(item)](jsi::Runtime &runtime) {
        if (auto self = weak.lock()) {
          self->handleEventOnJSThread(
              runtime, capturedItem.event, capturedItem.listenerId, capturedItem.payload);
        }
      });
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
    const std::shared_ptr<jsi::Function> &handler) {
  std::scoped_lock lock(eventHandlersMutex_);
  if (isInvalidated_.load(std::memory_order_relaxed)) {
    return 0;
  }
  auto listenerId = listenerIdCounter_.fetch_add(1, std::memory_order_relaxed);
  eventHandlers_[eventName][listenerId] = handler;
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
  if (isInvalidated_.load(std::memory_order_acquire)) {
    return false;
  }
  {
    std::scoped_lock lock(nonAudioProducerMutex_);
    if (!dispatchQueue_.enqueue(
            nonAudioProducer_,
            DispatchEvent{
                .event = eventName, .listenerId = listenerId, .payload = std::move(payload)})) {
      return false;
    }
  }
  itemsAvailable_.signal();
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
  if (isInvalidated_.load(std::memory_order_acquire) || !token.has_value()) {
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

void AudioEventHandlerRegistry::invalidate() {
  std::scoped_lock lock(eventHandlersMutex_);
  isInvalidated_.store(true, std::memory_order_release);
  eventHandlers_.clear();
}

void AudioEventHandlerRegistry::handleEventOnJSThread(
    jsi::Runtime &runtime,
    AudioEvent eventName,
    uint64_t listenerId,
    const AudioEventPayload &payload) {

  // Collect the matching handlers under the lock, then release it before
  // invoking. invokeHandler() calls into JS, which may re-enter
  // register/unregister; holding the lock across that would deadlock.
  std::vector<std::shared_ptr<jsi::Function>> handlers;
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
    const std::shared_ptr<jsi::Function> &handler,
    const AudioEventPayload &payload) {
  if (!handler || !handler->isFunction(runtime)) {
    return;
  }
  try {
    auto eventObject =
        std::visit([&runtime](auto &&p) -> jsi::Object { return p.toJsiObject(runtime); }, payload);
    handler->call(runtime, eventObject);
  } catch (const jsi::JSError &) {
    fprintf(stderr, "JSError while invoking audio event handler\n");
  } catch (const std::exception &e) {
    fprintf(stderr, "Exception while invoking audio event handler: %s\n", e.what());
  } catch (...) {
    fprintf(stderr, "Unknown exception while invoking audio event handler\n");
  }
}

} // namespace audioapi
