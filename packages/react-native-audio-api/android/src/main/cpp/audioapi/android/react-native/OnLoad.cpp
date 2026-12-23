#include <audioapi/android/react-native/AudioAPIModule.h>
#include <audioapi/android/system/SystemNativeMethods.h>

#include <fbjni/fbjni.h>

using namespace audioapi;

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *) {
  return facebook::jni::initialize(vm, [] {
    AudioAPIModule::registerNatives();
    registerSystemNativeMethods();
  });
}
