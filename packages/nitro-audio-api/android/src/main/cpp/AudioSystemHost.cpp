#include <HybridAudioAPIInstaller.hpp>

#include <audioapi/android/system/NativeFileInfo.hpp>
#include <audioapi/android/system/SystemNativeMethods.h>

#include <fbjni/fbjni.h>

#include <memory>
#include <mutex>

namespace margelo::nitro::nitroaudioapi {

namespace {

struct JNitroAudioAPIHost : public facebook::jni::JavaClass<JNitroAudioAPIHost> {
  static constexpr auto kJavaDescriptor = "Lcom/margelo/nitro/nitroaudioapi/NitroAudioAPIHost;";
  using EventDispatcher = ::audioapi::JniAudioEventDispatcher::jhybridobject;

  static void initialize(const facebook::jni::local_ref<EventDispatcher> &eventDispatcher) {
    static const auto method =
        javaClassStatic()->getStaticMethod<void(facebook::jni::alias_ref<EventDispatcher>)>(
            "initialize");
    method(javaClassStatic(), eventDispatcher);
  }
};

} // namespace

void initializeAudioSystem(const std::shared_ptr<::audioapi::EventDispatcher> &dispatcher) {
  // NitroUI owns the library's JNI_OnLoad. Its JS thread is the main thread, which finds the app's
  // classes just as well.
  static std::once_flag registered;
  std::call_once(registered, ::audioapi::registerSystemNativeMethods);

  JNitroAudioAPIHost::initialize(::audioapi::JniAudioEventDispatcher::newObjectCxxArgs(dispatcher));
  ::audioapi::NativeFileInfo::warmCache();
}

} // namespace margelo::nitro::nitroaudioapi
