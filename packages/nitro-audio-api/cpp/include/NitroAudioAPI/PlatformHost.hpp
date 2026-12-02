#pragma once

#include <audioapi/jsi/IJsThreadInvoker.h>
#include <jsi/jsi.h>

#include <memory>

namespace margelo::nitro::nitroaudioapi {

/// Installs the audio API into @p runtime through the platform's `AudioAPIHost`, replacing the
/// host a previous runtime installed (a reload). JS thread only.
void installPlatformHost(
    facebook::jsi::Runtime &runtime,
    std::shared_ptr<::audioapi::IJsThreadInvoker> jsInvoker);

} // namespace margelo::nitro::nitroaudioapi
