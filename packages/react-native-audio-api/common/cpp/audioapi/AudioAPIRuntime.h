#pragma once

#include <audioapi/AudioAPIModuleInstaller.h>
#include <audioapi/events/AudioEventHandlerRegistry.h>
#include <audioapi/jsi/JsThreadInvoker.h>
#include <audioapi/system/AudioSystem.h>
#include <audioapi/utils/Macros.h>

#include <jsi/jsi.h>

#include <concepts>
#include <memory>
#include <utility>

namespace audioapi {

/// @brief The library in one JS runtime: its event registry, the platform's `AudioSystem` and the
/// JSI globals over them. A host creates one per runtime, calls `install()` once and destroys it
/// when the runtime goes away, which detaches the platform (`AudioSystem::invalidate()`); nothing
/// else here depends on the host framework.
class AudioAPIRuntime {
 public:
  /// @brief Builds the platform's `System` over the registry it emits its events into and @p args,
  /// e.g. `AudioAPIRuntime(runtime, jsInvoker, std::in_place_type<IOSAudioSystem>)`, or on Android
  /// with the application `Context` and `ArtworkLoader` its Kotlin `AudioSystem` is built over.
  template <typename System, typename... Args>
    requires std::derived_from<System, AudioSystem> &&
                 std::constructible_from<
                     System,
                     std::shared_ptr<IAudioEventHandlerRegistry>,
                     Args...>
  AudioAPIRuntime(
      facebook::jsi::Runtime &runtime,
      std::shared_ptr<JsThreadInvoker> jsInvoker,
      std::in_place_type_t<System> /*system*/,
      Args &&...args)
      : runtime_(&runtime),
        jsInvoker_(std::move(jsInvoker)),
        eventRegistry_(std::make_shared<AudioEventHandlerRegistry>(jsInvoker_)),
        audioSystem_(std::make_shared<System>(eventRegistry_, std::forward<Args>(args)...)) {}

  /// @brief Sets the library's globals on the runtime. On the JS thread.
  void install() {
    AudioAPIModuleInstaller::injectJSIBindings(runtime_, jsInvoker_, eventRegistry_, audioSystem_);
  }

  /// Any thread. The globals may outlive it; their platform calls fail from then on.
  ~AudioAPIRuntime() {
    audioSystem_->invalidate();
  }
  DELETE_COPY_AND_MOVE(AudioAPIRuntime);

 private:
  facebook::jsi::Runtime *runtime_;
  std::shared_ptr<JsThreadInvoker> jsInvoker_;
  std::shared_ptr<AudioEventHandlerRegistry> eventRegistry_;
  std::shared_ptr<AudioSystem> audioSystem_;
};

} // namespace audioapi
