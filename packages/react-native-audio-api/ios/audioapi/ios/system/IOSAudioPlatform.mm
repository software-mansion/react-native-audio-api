#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/IOSAudioPlatform.h>
#import <audioapi/ios/system/SystemNotificationManager.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>

#include <audioapi/core/inputs/ActiveRecorderHandle.h>
#include <audioapi/core/inputs/RecordingSessionManager.h>

#include <utility>

namespace audioapi {

IOSAudioPlatform &IOSAudioPlatform::shared()
{
  static IOSAudioPlatform platform;
  return platform;
}

// Never touches the singletons: they call `shared()` from their own one-time init.
IOSAudioPlatform::IOSAudioPlatform()
    // Holds the recording session itself rather than reaching `ActiveRecorderHandle::global()`, a
    // static that exit destroys before a late cleanup could run.
    : clients_(
          std::make_shared<AudioClients>([recordingSession = RecordingSessionManager::global()] {
            // The recording stops first, so its file is finished while the engine still runs.
            ActiveRecorderHandle(recordingSession).stopAndReturnInfo();
            [[AudioEngine sharedInstance] cleanup];
            [[AudioSessionManager sharedInstance] cleanup];
            [[SystemNotificationManager sharedInstance] cleanup];
            [[NotificationRegistry sharedInstance] cleanup];
          }))
{
}

std::unique_ptr<AudioClientLease> IOSAudioPlatform::attach(
    std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry)
{
  auto lease = clients_->attach(std::move(eventRegistry));
  [[SystemNotificationManager sharedInstance] startObservingSystem];
  return lease;
}

std::shared_ptr<AudioEventSink> IOSAudioPlatform::eventSink() const
{
  return clients_;
}

} // namespace audioapi
