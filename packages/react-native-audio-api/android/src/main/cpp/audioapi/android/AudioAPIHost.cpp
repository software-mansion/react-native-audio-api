#include <audioapi/android/AudioAPIHost.h>

#include <audioapi/AudioAPIModuleInstaller.h>
#include <audioapi/android/system/NativeFileInfo.hpp>
#include <audioapi/events/AudioEventHandlerRegistry.h>

#include <memory>
#include <mutex>
#include <utility>

namespace audioapi {

namespace {

struct InstalledEventRegistry {
  std::mutex mutex;
  std::shared_ptr<AudioEventHandlerRegistry> registry;
};

InstalledEventRegistry &installed() {
  static InstalledEventRegistry instance;
  return instance;
}

} // namespace

void AudioAPIHost::install(
    facebook::jsi::Runtime &runtime,
    std::shared_ptr<IJsThreadInvoker> jsInvoker) {
  // cache app directory paths on the attached thread
  NativeFileInfo::warmCache();

  auto eventRegistry = std::make_shared<AudioEventHandlerRegistry>(jsInvoker);
  AudioAPIModuleInstaller::injectJSIBindings(&runtime, std::move(jsInvoker), eventRegistry);

  // The previous runtime's registry swaps into eventRegistry, destroyed after the lock is released.
  auto &current = installed();
  std::scoped_lock lock(current.mutex);
  current.registry.swap(eventRegistry);
}

void AudioAPIHost::dispatchEvent(AudioEvent event, AudioEventPayload payload) {
  std::shared_ptr<AudioEventHandlerRegistry> eventRegistry;
  {
    auto &current = installed();
    std::scoped_lock lock(current.mutex);
    eventRegistry = current.registry;
  }
  if (eventRegistry != nullptr) {
    eventRegistry->dispatchEvent(event, kBroadcastListenerId, std::move(payload));
  }
}

} // namespace audioapi
