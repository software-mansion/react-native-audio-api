#pragma once

#include <audioapi/events/EventDispatcher.h>
#include <fbjni/fbjni.h>

#include <memory>

namespace audioapi {

using namespace facebook;

/// @brief The native half of Kotlin's `AudioEventDispatcher`: lets the Kotlin system code send
/// events to the `EventDispatcher` the host created.
/// @note Created from C++ only, with `newObjectCxxArgs`.
class JniAudioEventDispatcher : public jni::HybridClass<JniAudioEventDispatcher> {
 public:
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/AudioEventDispatcher;";

  static void registerNatives();

 private:
  friend HybridBase;

  explicit JniAudioEventDispatcher(std::shared_ptr<EventDispatcher> dispatcher);

  void broadcastEvent(
      jint eventOrdinal,
      const jni::alias_ref<jni::JMap<jstring, jobject>> &eventBody);

  std::shared_ptr<EventDispatcher> dispatcher_;
};

} // namespace audioapi
