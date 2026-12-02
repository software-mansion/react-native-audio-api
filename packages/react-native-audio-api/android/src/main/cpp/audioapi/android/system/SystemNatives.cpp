#include <audioapi/android/system/NativeAudioEvents.h>
#include <audioapi/android/system/NativeInputRouting.h>
#include <audioapi/android/system/NativeRecorderControl.h>
#include <audioapi/android/system/SystemNatives.h>

namespace audioapi {

void registerSystemNatives() {
  NativeAudioEvents::registerNatives();
  NativeRecorderControl::registerNatives();
  NativeInputRouting::registerNatives();
}

} // namespace audioapi
