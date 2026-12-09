#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/IOSAudioSystem.h>
#import <audioapi/ios/system/SystemNotificationManager.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>
#import <audioapi/ios/utils/IOSUtils.h>

#include <audioapi/core/inputs/ActiveRecorderHandle.h>
#include <audioapi/events/IAudioEventHandlerRegistry.h>

#include <type_traits>
#include <utility>
#include <vector>

namespace audioapi {

namespace {

/// @param devices the entries of `AudioSessionManager`'s `parseDeviceList:`.
std::vector<AudioDeviceInfo> devicesFrom(NSArray<NSDictionary *> *devices)
{
  std::vector<AudioDeviceInfo> deviceInfos;
  deviceInfos.reserve(devices.count);
  for (NSDictionary *device in devices) {
    deviceInfos.push_back(
        AudioDeviceInfo{
            .id = toStdString(device[@"id"]),
            .name = toStdString(device[@"name"]),
            .category = toStdString(device[@"category"]),
        });
  }
  return deviceInfos;
}

id toObjC(const NotificationValue &value)
{
  return std::visit(
      [](const auto &alternative) -> id {
        using Alternative = std::decay_t<decltype(alternative)>;
        if constexpr (std::is_same_v<Alternative, bool>) {
          return @(static_cast<BOOL>(alternative));
        } else if constexpr (std::is_same_v<Alternative, double>) {
          return @(alternative);
        } else if constexpr (std::is_same_v<Alternative, std::string>) {
          return toNSString(alternative);
        } else {
          NSMutableDictionary<NSString *, NSString *> *object =
              [NSMutableDictionary dictionaryWithCapacity:alternative.size()];
          for (const auto &[key, string] : alternative) {
            object[toNSString(key)] = toNSString(string);
          }
          return object;
        }
      },
      value);
}

NSDictionary *toNSDictionary(const NotificationOptions &options)
{
  NSMutableDictionary *dictionary = [NSMutableDictionary dictionaryWithCapacity:options.size()];
  for (const auto &[key, value] : options) {
    dictionary[toNSString(key)] = toObjC(value);
  }
  return dictionary;
}

} // namespace

IOSAudioSystem::IOSAudioSystem(std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry)
{
  AudioSessionManager *sessionManager = [[AudioSessionManager alloc] init];
  AudioEngine *audioEngine = [[AudioEngine alloc] init];
  platformComponents_ = PlatformComponents{
      .audioEngine = audioEngine,
      .sessionManager = sessionManager,
      .notificationManager = [[SystemNotificationManager alloc] initWithAudioEngine:audioEngine
                                                                audioSessionManager:sessionManager
                                                                      eventRegistry:eventRegistry],
      .notificationRegistry =
          [[NotificationRegistry alloc] initWithEventRegistry:std::move(eventRegistry)],
  };
}

IOSAudioSystem::IOSAudioSystem(
    AudioEngine *audioEngine,
    AudioSessionManager *sessionManager,
    SystemNotificationManager *notificationManager,
    NotificationRegistry *notificationRegistry)
    : platformComponents_{
          .audioEngine = audioEngine,
          .sessionManager = sessionManager,
          .notificationManager = notificationManager,
          .notificationRegistry = notificationRegistry,
      }
{
}

void IOSAudioSystem::invalidate()
{
  PlatformComponents platformComponents;
  {
    std::scoped_lock lock(platformComponentsMutex_);
    platformComponents = std::exchange(platformComponents_, PlatformComponents{});
  }

  [platformComponents.audioEngine cleanup];
  [platformComponents.notificationManager cleanup];
  [platformComponents.sessionManager cleanup];
  [platformComponents.notificationRegistry cleanup];
}

IOSAudioSystem::PlatformComponents IOSAudioSystem::platformComponentsSnapshot()
{
  std::scoped_lock lock(platformComponentsMutex_);
  return platformComponents_;
}

void IOSAudioSystem::handleSessionDeactivation(const PlatformComponents &platformComponents)
{
  AudioSessionManager *sessionManager = platformComponents.sessionManager;
  AudioEngine *audioEngine = platformComponents.audioEngine;
  runOnMainThread(^{
    [sessionManager markInactive];
    [audioEngine onSessionDeactivated];
  });
}

double IOSAudioSystem::devicePreferredSampleRate()
{
  return [[platformComponentsSnapshot().sessionManager getDevicePreferredSampleRate] doubleValue];
}

double IOSAudioSystem::systemVolume()
{
  return [[platformComponentsSnapshot().sessionManager getSystemVolume] doubleValue];
}

SystemResult<NoneType> IOSAudioSystem::setAudioSessionActivity(bool enabled)
{
  const PlatformComponents platformComponents = platformComponentsSnapshot();
  AudioSessionManager *sessionManager = platformComponents.sessionManager;
  if (sessionManager == nil) {
    return Err([AudioAPIError toSystemError:[AudioAPIError systemInvalidated]]);
  }

  // Deactivating the session underneath a live recording would corrupt its output, so
  // the recording is finalized first
  if (!enabled) {
    ActiveRecorderHandle::global().stopAndReturnInfo();
  }

  NSError *error = nil;
  const BOOL managedSessionWasActive =
      sessionManager.shouldManageSession && sessionManager.isActive;

  if (![sessionManager setActive:enabled error:&error]) {
    return Err([AudioAPIError toSystemError:[AudioAPIError sessionActivityChangeFailed:error]]);
  }

  if (!enabled && managedSessionWasActive) {
    handleSessionDeactivation(platformComponents);
  }

  return Ok(None);
}

void IOSAudioSystem::setSystemOptions(
    const IOSSessionOptions &ios,
    const AndroidSessionOptions & /* android */)
{
  AudioSessionManager *sessionManager = platformComponentsSnapshot().sessionManager;
  if (!sessionManager.shouldManageSession) {
    [sessionManager setShouldManageSession:true];
  }

  [sessionManager setSessionOptions:ios];
}

void IOSAudioSystem::disableSessionManagement()
{
  [platformComponentsSnapshot().sessionManager disableSessionManagement];
}

void IOSAudioSystem::observeAudioInterruptions(AudioFocusType /* focusType */, bool enabled)
{
  [platformComponentsSnapshot().notificationManager observeAudioInterruptions:enabled];
}

void IOSAudioSystem::activelyReclaimSession(bool enabled)
{
  [platformComponentsSnapshot().notificationManager activelyReclaimSession:enabled];
}

void IOSAudioSystem::observeVolumeChanges(bool enabled)
{
  [platformComponentsSnapshot().notificationManager observeVolumeChanges:enabled];
}

SystemResult<AudioDevicesInfo> IOSAudioSystem::getDevicesInfo()
{
  AudioSessionManager *sessionManager = platformComponentsSnapshot().sessionManager;
  if (sessionManager == nil) {
    return Err([AudioAPIError toSystemError:[AudioAPIError systemInvalidated]]);
  }

  NSDictionary<NSString *, NSArray<NSDictionary *> *> *devicesInfo = [sessionManager devicesInfo];
  return Ok(
      AudioDevicesInfo{
          .availableInputs = devicesFrom(devicesInfo[@"availableInputs"]),
          .availableOutputs = devicesFrom(devicesInfo[@"availableOutputs"]),
          .currentInputs = devicesFrom(devicesInfo[@"currentInputs"]),
          .currentOutputs = devicesFrom(devicesInfo[@"currentOutputs"]),
      });
}

SystemResult<NoneType> IOSAudioSystem::setInputDevice(const std::optional<std::string> &deviceId)
{
  AudioSessionManager *sessionManager = platformComponentsSnapshot().sessionManager;
  if (sessionManager == nil) {
    return Err([AudioAPIError toSystemError:[AudioAPIError systemInvalidated]]);
  }

  NSError *error = nil;
  NSString *deviceUID = deviceId.has_value() ? toNSString(*deviceId) : nil;
  if (![sessionManager setInputDevice:deviceUID error:&error]) {
    return Err([AudioAPIError toSystemError:error]);
  }
  return Ok(None);
}

// iOS routes communication through the audio session, so the Android communication device is
// accepted and ignored, like the Android options of setSystemOptions.
SystemResult<NoneType> IOSAudioSystem::setCommunicationDevice(CommunicationDevice /* device */)
{
  return Ok(None);
}

SystemResult<std::optional<AudioDeviceInfo>> IOSAudioSystem::getCommunicationDevice()
{
  return Ok(std::optional<AudioDeviceInfo>());
}

SystemResult<NoneType> IOSAudioSystem::showNotification(
    NotificationType type,
    const std::string &key,
    const NotificationOptions &options)
{
  NotificationRegistry *registry = platformComponentsSnapshot().notificationRegistry;
  if (registry == nil) {
    return Err([AudioAPIError toSystemError:[AudioAPIError systemInvalidated]]);
  }

  NSString *notificationKey = toNSString(key);
  NSDictionary *notificationOptions = toNSDictionary(options);
  __block BOOL success = NO;
  runOnMainThread(^{
    success = [registry showNotificationWithType:type
                                             key:notificationKey
                                         options:notificationOptions];
  });
  if (!success) {
    return Err([AudioAPIError toSystemError:[AudioAPIError notificationShowFailed]]);
  }
  return Ok(None);
}

SystemResult<NoneType> IOSAudioSystem::hideNotification(const std::string &key)
{
  NotificationRegistry *registry = platformComponentsSnapshot().notificationRegistry;
  if (registry == nil) {
    return Err([AudioAPIError toSystemError:[AudioAPIError systemInvalidated]]);
  }

  NSString *notificationKey = toNSString(key);
  __block BOOL success = NO;
  runOnMainThread(^{ success = [registry hideNotificationWithKey:notificationKey]; });
  if (!success) {
    return Err([AudioAPIError toSystemError:[AudioAPIError notificationHideFailed]]);
  }
  return Ok(None);
}

SystemResult<bool> IOSAudioSystem::isNotificationActive(const std::string &key)
{
  NotificationRegistry *registry = platformComponentsSnapshot().notificationRegistry;
  if (registry == nil) {
    return Err([AudioAPIError toSystemError:[AudioAPIError systemInvalidated]]);
  }

  NSString *notificationKey = toNSString(key);
  __block BOOL isActive = NO;
  runOnMainThread(^{ isActive = [registry isNotificationActiveWithKey:notificationKey]; });
  return Ok(static_cast<bool>(isActive));
}

} // namespace audioapi
