#include <audioapi/android/JniEventPayloadParser.h>
#include <audioapi/android/system/AndroidAudioSystem.h>
#include <audioapi/android/utils/JniUtils.h>

#include <android/log.h>

#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace audioapi {

using namespace android::jni_utils;

namespace {

constexpr auto LOG_TAG = "RNAudioAPI.AndroidAudioSystem";

struct JAudioDeviceDescription : jni::JavaClass<JAudioDeviceDescription> {
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/AudioDeviceDescription;";

  [[nodiscard]] AudioDeviceInfo toCpp() const {
    static const auto id = javaClassStatic()->getField<jstring>("id");
    static const auto name = javaClassStatic()->getField<jstring>("name");
    static const auto category = javaClassStatic()->getField<jstring>("category");
    return {
        .id = getFieldValue(id)->toStdString(),
        .name = getFieldValue(name)->toStdString(),
        .category = getFieldValue(category)->toStdString(),
    };
  }
};

using JAudioDeviceDescriptions = jni::JArrayClass<JAudioDeviceDescription::javaobject>;

std::vector<AudioDeviceInfo> devicesOf(
    jni::alias_ref<JAudioDeviceDescriptions::javaobject> descriptions) {
  std::vector<AudioDeviceInfo> devices;
  devices.reserve(descriptions->size());
  for (size_t i = 0; i < descriptions->size(); ++i) {
    devices.push_back(descriptions->getElement(i)->toCpp());
  }
  return devices;
}

struct JAudioDevicesDescription : jni::JavaClass<JAudioDevicesDescription> {
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/AudioDevicesDescription;";

  [[nodiscard]] AudioDevicesInfo toCpp() const {
    using Field = JAudioDeviceDescriptions::javaobject;
    static const auto currentInputs = javaClassStatic()->getField<Field>("currentInputs");
    static const auto availableInputs = javaClassStatic()->getField<Field>("availableInputs");
    static const auto availableOutputs = javaClassStatic()->getField<Field>("availableOutputs");
    return {
        .availableInputs = devicesOf(getFieldValue(availableInputs)),
        .availableOutputs = devicesOf(getFieldValue(availableOutputs)),
        .currentInputs = devicesOf(getFieldValue(currentInputs)),
        .currentOutputs = {},
    };
  }
};

jni::local_ref<jobject> notificationValueToJava(const NotificationValue &value) {
  return std::visit(
      [](const auto &field) -> jni::local_ref<jobject> {
        using Field = std::decay_t<decltype(field)>;
        if constexpr (std::is_same_v<Field, bool>) {
          return jni::static_ref_cast<jobject>(jni::JBoolean::valueOf(field));
        } else if constexpr (std::is_same_v<Field, double>) {
          return jni::static_ref_cast<jobject>(jni::JDouble::valueOf(field));
        } else if constexpr (std::is_same_v<Field, std::string>) {
          return jni::static_ref_cast<jobject>(jni::make_jstring(field));
        } else {
          auto strings = jni::JHashMap<jstring, jstring>::create(static_cast<int>(field.size()));
          for (const auto &[key, string] : field) {
            strings->put(jni::make_jstring(key), jni::make_jstring(string));
          }
          return jni::static_ref_cast<jobject>(strings);
        }
      },
      value);
}

/// Kotlin reads it as `NotificationOptions`.
jni::local_ref<jni::JHashMap<jstring, jobject>> notificationOptionsToJava(
    const NotificationOptions &options) {
  auto map = jni::JHashMap<jstring, jobject>::create(static_cast<int>(options.size()));
  for (const auto &[key, value] : options) {
    map->put(jni::make_jstring(key), notificationValueToJava(value));
  }
  return map;
}

/// For calls JS does not wait on: nothing else would report their failure.
void logFailure(const char *call, const SystemResult<NoneType> &result) {
  if (result.is_err()) {
    __android_log_print(
        ANDROID_LOG_ERROR, LOG_TAG, "%s failed: %s", call, result.unwrap_err().message.c_str());
  }
}

template <typename Signature>
auto kotlinMethod(const char *name) {
  return AndroidAudioSystem::JAudioSystem::javaClassStatic()->getMethod<Signature>(name);
}

} // namespace

AndroidAudioSystem::AndroidAudioSystem(
    std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry,
    const jni::alias_ref<JContext::javaobject> &applicationContext,
    const jni::alias_ref<JArtworkLoader::javaobject> &artworkLoader)
    : kotlin_(
          jni::make_global(JAudioSystem::create(applicationContext, artworkLoader, runtimeId_))) {
  std::scoped_lock lock(registriesMutex_);
  registries_.insert_or_assign(runtimeId_, std::move(eventRegistry));
}

AndroidAudioSystem::~AndroidAudioSystem() {
  invalidate();
  // Any thread, so attached for the release of the reference.
  jni::ThreadScope::WithClassLoader([this] { kotlin_.reset(); });
}

void AndroidAudioSystem::broadcastEvent(
    jni::alias_ref<jni::JClass> /*clazz*/,
    jint runtimeId,
    jint eventOrdinal,
    const jni::alias_ref<jni::JMap<jstring, jobject>> &eventBody) {
  auto event = static_cast<AudioEvent>(eventOrdinal);
  auto payload = buildPayloadFromJniMap(event, eventBody);
  // Under the lock (it only enqueues), so none is in flight once `invalidate()` returns.
  std::scoped_lock lock(registriesMutex_);
  if (auto registry = registries_.find(runtimeId); registry != registries_.end()) {
    registry->second->broadcastEvent(event, std::move(payload));
  }
}

void AndroidAudioSystem::registerNatives() {
  JAudioSystem::javaClassStatic()->registerNatives({
      makeNativeMethod("broadcastEvent", AndroidAudioSystem::broadcastEvent),
  });
}

template <typename T, typename Call>
SystemResult<T> AndroidAudioSystem::callKotlin(Call &&call) {
  if (invalidated_) {
    return Err(SystemError{.message = "The audio system has been invalidated"});
  }
  return callJava<T>(std::forward<Call>(call));
}

void AndroidAudioSystem::invalidate() {
  if (invalidated_.exchange(true)) {
    return;
  }
  {
    std::scoped_lock lock(registriesMutex_);
    registries_.erase(runtimeId_);
  }
  // Outside the lock: the cleanup can emit events, which come back through `broadcastEvent`.
  logFailure("cleanup", callJava<NoneType>([this] {
               static const auto method = kotlinMethod<void()>("cleanup");
               method(kotlin_);
               return None;
             }));
}

double AndroidAudioSystem::devicePreferredSampleRate() {
  auto sampleRate = callKotlin<double>([this] {
    static const auto method = kotlinMethod<jdouble()>("devicePreferredSampleRate");
    return method(kotlin_);
  });
  if (sampleRate.is_err()) {
    throw std::runtime_error(std::move(sampleRate).unwrap_err().message);
  }
  return std::move(sampleRate).unwrap();
}

double AndroidAudioSystem::systemVolume() {
  auto volume = callKotlin<double>([this] {
    static const auto method = kotlinMethod<jdouble()>("systemVolume");
    return method(kotlin_);
  });
  if (volume.is_err()) {
    throw std::runtime_error(std::move(volume).unwrap_err().message);
  }
  return std::move(volume).unwrap();
}

SystemResult<NoneType> AndroidAudioSystem::setAudioSessionActivity(bool enabled) {
  return callKotlin<NoneType>([this, enabled] {
    static const auto method = kotlinMethod<void(jboolean)>("setAudioSessionActivity");
    method(kotlin_, static_cast<jboolean>(enabled));
    return None;
  });
}

void AndroidAudioSystem::setSystemOptions(
    const IOSSessionOptions & /*ios*/,
    const AndroidSessionOptions &android) {
  logFailure("setSystemOptions", callKotlin<NoneType>([this, &android] {
               static const auto method = kotlinMethod<void(jstring, jstring)>("setSystemOptions");
               method(
                   kotlin_,
                   optionalJsNameJString(android.mode).get(),
                   optionalJsNameJString(android.communicationDevice).get());
               return None;
             }));
}

void AndroidAudioSystem::disableSessionManagement() {
  // Android has no session for the library to stop managing.
}

void AndroidAudioSystem::observeAudioInterruptions(AudioFocusType focusType, bool enabled) {
  logFailure("observeAudioInterruptions", callKotlin<NoneType>([this, focusType, enabled] {
               static const auto method =
                   kotlinMethod<void(jstring, jboolean)>("observeAudioInterruptions");
               method(kotlin_, jsNameJString(focusType).get(), static_cast<jboolean>(enabled));
               return None;
             }));
}

void AndroidAudioSystem::activelyReclaimSession(bool /*enabled*/) {
  // Reclaiming the session after an interruption is an iOS behavior.
}

void AndroidAudioSystem::observeVolumeChanges(bool enabled) {
  logFailure("observeVolumeChanges", callKotlin<NoneType>([this, enabled] {
               static const auto method = kotlinMethod<void(jboolean)>("observeVolumeChanges");
               method(kotlin_, static_cast<jboolean>(enabled));
               return None;
             }));
}

SystemResult<AudioDevicesInfo> AndroidAudioSystem::getDevicesInfo() {
  return callKotlin<AudioDevicesInfo>([this] {
    static const auto method =
        kotlinMethod<JAudioDevicesDescription::javaobject()>("getDevicesInfo");
    return method(kotlin_)->toCpp();
  });
}

SystemResult<NoneType> AndroidAudioSystem::setInputDevice(
    const std::optional<std::string> &deviceId) {
  return callKotlin<NoneType>([this, &deviceId] {
    static const auto method = kotlinMethod<void(jstring)>("setInputDevice");
    method(kotlin_, optionalJString(deviceId).get());
    return None;
  });
}

SystemResult<NoneType> AndroidAudioSystem::setCommunicationDevice(CommunicationDevice device) {
  return callKotlin<NoneType>([this, device] {
    static const auto method = kotlinMethod<void(jstring)>("setCommunicationDevice");
    method(kotlin_, jsNameJString(device).get());
    return None;
  });
}

SystemResult<std::optional<AudioDeviceInfo>> AndroidAudioSystem::getCommunicationDevice() {
  return callKotlin<std::optional<AudioDeviceInfo>>([this]() -> std::optional<AudioDeviceInfo> {
    static const auto method =
        kotlinMethod<JAudioDeviceDescription::javaobject()>("getCommunicationDevice");
    auto device = method(kotlin_);
    if (!device) {
      return std::nullopt;
    }
    return device->toCpp();
  });
}

SystemResult<NoneType> AndroidAudioSystem::showNotification(
    NotificationType type,
    const std::string &key,
    const NotificationOptions &options) {
  return callKotlin<NoneType>([this, type, &key, &options] {
    static const auto method =
        kotlinMethod<void(jstring, jstring, jni::JMap<jstring, jobject>::javaobject)>(
            "showNotification");
    method(
        kotlin_,
        jsNameJString(type).get(),
        jni::make_jstring(key).get(),
        notificationOptionsToJava(options).get());
    return None;
  });
}

SystemResult<NoneType> AndroidAudioSystem::hideNotification(const std::string &key) {
  return callKotlin<NoneType>([this, &key] {
    static const auto method = kotlinMethod<void(jstring)>("hideNotification");
    method(kotlin_, jni::make_jstring(key).get());
    return None;
  });
}

SystemResult<bool> AndroidAudioSystem::isNotificationActive(const std::string &key) {
  return callKotlin<bool>([this, &key] {
    static const auto method = kotlinMethod<jboolean(jstring)>("isNotificationActive");
    return static_cast<bool>(method(kotlin_, jni::make_jstring(key).get()));
  });
}

} // namespace audioapi
