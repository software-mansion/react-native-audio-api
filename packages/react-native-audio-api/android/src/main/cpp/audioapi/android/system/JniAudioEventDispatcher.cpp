#include <audioapi/android/events/JniEventPayloadParser.h>
#include <audioapi/android/system/JniAudioEventDispatcher.h>

#include <memory>
#include <utility>

namespace audioapi {

JniAudioEventDispatcher::JniAudioEventDispatcher(std::shared_ptr<EventDispatcher> dispatcher)
    : dispatcher_(std::move(dispatcher)) {}

void JniAudioEventDispatcher::registerNatives() {
  registerHybrid({
      makeNativeMethod("broadcastEvent", JniAudioEventDispatcher::broadcastEvent),
  });
}

void JniAudioEventDispatcher::broadcastEvent(
    jint eventOrdinal,
    const jni::alias_ref<jni::JMap<jstring, jobject>> &eventBody) {
  auto event = static_cast<AudioEvent>(eventOrdinal);
  dispatcher_->broadcastEvent(event, buildPayloadFromJniMap(event, eventBody));
}

} // namespace audioapi
