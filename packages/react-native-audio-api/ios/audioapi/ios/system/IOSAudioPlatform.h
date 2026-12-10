#pragma once

#include <audioapi/events/AudioEventSink.h>
#include <audioapi/events/IAudioEventHandlerRegistry.h>
#include <audioapi/system/AudioClients.h>
#include <audioapi/utils/Macros.h>

#include <memory>

namespace audioapi {

/// @brief Which runtime the app's audio singletons (`AudioEngine`, `AudioSessionManager`,
/// `SystemNotificationManager`, `NotificationRegistry`) serve, and their cleanup.
///
/// A runtime `attach`es and keeps the lease while it uses the library; the newest one gets the
/// events the singletons broadcast into `eventSink()`. The singletons are cleaned up when the
/// current lease is dropped or a newer runtime attaches (see `AudioClients`): the recording stops
/// first, so its file is finished while the engine still runs, then the engine, the session, the
/// observers and the notifications go back to how a newly started app has them.
class IOSAudioPlatform {
 public:
  static IOSAudioPlatform &shared();

  DELETE_COPY_AND_MOVE(IOSAudioPlatform);

  [[nodiscard]] std::unique_ptr<AudioClientLease> attach(
      std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry);

  /// @return Where the singletons broadcast; they share its ownership.
  [[nodiscard]] std::shared_ptr<AudioEventSink> eventSink() const;

 private:
  IOSAudioPlatform();

  /// Shared with the singletons and every lease, so destroying the platform at exit leaves them
  /// a working sink.
  std::shared_ptr<AudioClients> clients_;
};

} // namespace audioapi
