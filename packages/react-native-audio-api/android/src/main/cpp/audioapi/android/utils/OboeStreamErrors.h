#pragma once

#include <oboe/Oboe.h>

namespace audioapi {

/// @brief Whether a stream that Oboe closed with @p error is worth reopening.
/// AAudio reports a callback write that stalls because the device went away as `ErrorTimeout`
/// (Oboe even rewrites it to `ErrorDisconnected` on Android 11), so both mean the device is gone.
/// Every other code is fatal. Oboe closes the stream for all of them before `onErrorAfterClose`.
inline bool isDeviceLost(oboe::Result error) {
  return error == oboe::Result::ErrorDisconnected || error == oboe::Result::ErrorTimeout;
}

} // namespace audioapi
