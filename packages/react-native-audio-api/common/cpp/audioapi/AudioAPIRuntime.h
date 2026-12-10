#pragma once

#include <audioapi/AudioAPIModuleInstaller.h>
#include <audioapi/events/AudioEventHandlerRegistry.h>
#include <audioapi/jsi/JsThreadInvoker.h>
#include <audioapi/system/AudioClients.h>
#include <audioapi/system/AudioSystem.h>
#include <audioapi/utils/Macros.h>

#include <jsi/jsi.h>

#include <concepts>
#include <memory>
#include <utility>

namespace audioapi {

/// @brief The library in one JS runtime: its event registry, the platform's `AudioSystem` and the
/// JSI globals over them. A host creates one per runtime, calls `install()` once and destroys it
/// when the runtime goes away, which detaches it from `AudioClients::shared()`; nothing else here depends on
/// the host framework.
class AudioAPIRuntime {
 public:
  /// @brief Attaches the runtime to `AudioClients::shared()` (the app's components' events go to its
  /// registry from now on), then builds the platform's `System` from the lease and @p args, e.g.
  /// `AudioAPIRuntime(runtime, jsInvoker, std::in_place_type<IOSAudioSystem>)`, or on Android with
  /// the application `Context` and `ArtworkLoader` its components are built over.
  template <typename System, typename... Args>
    requires std::derived_from<System, AudioSystem> &&
                 std::constructible_from<System, std::shared_ptr<AudioClientLease>, Args...>
  AudioAPIRuntime(
      facebook::jsi::Runtime &runtime,
      std::shared_ptr<JsThreadInvoker> jsInvoker,
      std::in_place_type_t<System> /*system*/,
      Args &&...args)
      : runtime_(&runtime),
        jsInvoker_(std::move(jsInvoker)),
        eventRegistry_(std::make_shared<AudioEventHandlerRegistry>(jsInvoker_)),
        // Before the system: it is built only once the previous runtime was cleaned up.
        lease_(AudioClients::shared()->attach(eventRegistry_)),
        audioSystem_(std::make_shared<System>(lease_, std::forward<Args>(args)...)) {}

  /// @brief Sets the library's globals on the runtime. On the JS thread.
  void install() {
    AudioAPIModuleInstaller::injectJSIBindings(runtime_, jsInvoker_, eventRegistry_, audioSystem_);
  }

  /// Any thread. The globals may outlive it, holding the lease; their platform calls fail from
  /// then on.
  ~AudioAPIRuntime() {
    lease_->release();
  }
  DELETE_COPY_AND_MOVE(AudioAPIRuntime);

 private:
  facebook::jsi::Runtime *runtime_;
  std::shared_ptr<JsThreadInvoker> jsInvoker_;
  std::shared_ptr<AudioEventHandlerRegistry> eventRegistry_;
  /// Shared with the system, which checks it on every call.
  std::shared_ptr<AudioClientLease> lease_;
  std::shared_ptr<AudioSystem> audioSystem_;
};

} // namespace audioapi
