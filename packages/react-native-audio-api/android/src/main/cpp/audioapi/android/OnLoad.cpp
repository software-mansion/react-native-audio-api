#include <audioapi/android/AudioAPIModule.h>
#include <audioapi/android/system/JniAudioEventDispatcher.h>
#include <audioapi/android/system/NativeInputRouting.h>
#include <audioapi/android/system/NativeRecorderControl.h>

#include <fbjni/fbjni.h>

using namespace audioapi;

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *) {
  return facebook::jni::initialize(vm, [] {
    AudioAPIModule::registerNatives();
    JniAudioEventDispatcher::registerNatives();
    NativeRecorderControl::registerNatives();
    NativeInputRouting::registerNatives();
  });
}
