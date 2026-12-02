#pragma once

#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/jsi/IJsThreadInvoker.h>
#include <jsi/jsi.h>

#include <memory>

namespace audioapi {

/// @brief The audio API's Android side, whatever host installs it into JS: React Native's
/// `AudioAPIModule`, or a nitro-ui module.
///
/// Process-wide, like the Kotlin system singletons whose events it carries to JS: the latest
/// `install` owns the event registry, so a reload replaces the previous runtime's. Until then the
/// old registry may still dispatch, which is safe: its handlers were released with their runtime,
/// and the invoker drops work once its runtime is gone (`IJsThreadInvoker`). Imports nothing from
/// React Native: a host hands it a runtime and a JS-thread invoker.
class AudioAPIHost {
 public:
  /// @brief Installs the JSI bindings into @p runtime. JS thread only.
  static void install(facebook::jsi::Runtime &runtime, std::shared_ptr<IJsThreadInvoker> jsInvoker);

  /// @brief Sends a system event (interruption, volume change, notification action, ...) to every
  /// JS listener of @p event. Callable from any thread; dropped while nothing is installed.
  static void dispatchEvent(AudioEvent event, AudioEventPayload payload);
};

} // namespace audioapi
