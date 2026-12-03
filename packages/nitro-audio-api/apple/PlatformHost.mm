#import <Foundation/Foundation.h>

#include <NitroAudioAPI/PlatformHost.hpp>
#import <audioapi/ios/AudioAPIHost.h>
#import "NitroAudioAPIHost.h"

#include <utility>

namespace {
// React Native keeps its host on the TurboModule and cleans it up in `invalidate`; NitroUI has no
// such hook, so a new install (a reload) cleans up the previous runtime's host instead.
AudioAPIHost *currentHost = nil;
} // namespace

AudioAPIHost *NitroAudioAPICurrentHost(void)
{
  return currentHost;
}

namespace margelo::nitro::nitroaudioapi {

void installPlatformHost(
    facebook::jsi::Runtime &runtime,
    std::shared_ptr<::audioapi::IJsThreadInvoker> jsInvoker)
{
  [currentHost cleanup];
  currentHost = [[AudioAPIHost alloc] initWithJsInvoker:std::move(jsInvoker)];
  [currentHost installIntoRuntime:runtime];
}

} // namespace margelo::nitro::nitroaudioapi
