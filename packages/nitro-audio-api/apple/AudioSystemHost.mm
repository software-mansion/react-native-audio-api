#import <HybridAudioAPIInstaller.hpp>

#import <audioapi/events/EventDispatcher.h>
#import <audioapi/ios/system/AudioSystem.h>

#include <memory>

namespace margelo::nitro::nitroaudioapi {

void initializeAudioSystem(const std::shared_ptr<::audioapi::EventDispatcher> &dispatcher)
{
  [AudioSystem startWithEventDispatcher:dispatcher];
}

} // namespace margelo::nitro::nitroaudioapi
