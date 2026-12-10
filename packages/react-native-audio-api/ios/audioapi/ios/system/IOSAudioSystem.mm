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

// iOS's components are app-wide singletons: the cleanup returns them to how a newly started app
// has them.
const std::shared_ptr<AudioClients> &AudioClients::shared()
{
  static const auto clients = forPlatform([] {
    [[AudioEngine sharedInstance] cleanup];
    [[AudioSessionManager sharedInstance] cleanup];
    [[SystemNotificationManager sharedInstance] cleanup];
    [[NotificationRegistry sharedInstance] cleanup];
  });
  return clients;
}

IOSAudioSystem::IOSAudioSystem(std::shared_ptr<AudioClientLease> lease) : lease_(std::move(lease))
{
  [[SystemNotificationManager sharedInstance] startObservingSystem];
}

double IOSAudioSystem::devicePreferredSampleRate()
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return 0;
  }

  return [[[AudioSessionManager sharedInstance] getDevicePreferredSampleRate] doubleValue];
}

double IOSAudioSystem::systemVolume()
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return 0;
  }

  return [[[AudioSessionManager sharedInstance] getSystemVolume] doubleValue];
}

SystemResult<NoneType> IOSAudioSystem::setAudioSessionActivity(bool enabled)
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return Err(notCurrentRuntimeError());
  }

  AudioSessionManager *sessionManager = [AudioSessionManager sharedInstance];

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
    // Tells the session manager and the engine, on the main thread, and waits for them.
    AudioEngine *audioEngine = [AudioEngine sharedInstance];
    runOnMainThread(^{
      [sessionManager markInactive];
      [audioEngine onSessionDeactivated];
    });
  }

  return Ok(None);
}

void IOSAudioSystem::setSystemOptions(
    const IOSSessionOptions &ios,
    const AndroidSessionOptions & /* android */)
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return;
  }

  AudioSessionManager *sessionManager = [AudioSessionManager sharedInstance];
  if (!sessionManager.shouldManageSession) {
    [sessionManager setShouldManageSession:true];
  }

  [sessionManager setSessionOptions:ios];
}

void IOSAudioSystem::disableSessionManagement()
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return;
  }

  [[AudioSessionManager sharedInstance] disableSessionManagement];
}

void IOSAudioSystem::observeAudioInterruptions(AudioFocusType /* focusType */, bool enabled)
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return;
  }

  [[SystemNotificationManager sharedInstance] observeAudioInterruptions:enabled];
}

void IOSAudioSystem::activelyReclaimSession(bool enabled)
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return;
  }

  [[SystemNotificationManager sharedInstance] activelyReclaimSession:enabled];
}

void IOSAudioSystem::observeVolumeChanges(bool enabled)
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return;
  }

  [[SystemNotificationManager sharedInstance] observeVolumeChanges:enabled];
}

SystemResult<AudioDevicesInfo> IOSAudioSystem::getDevicesInfo()
{
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return Err(notCurrentRuntimeError());
  }

  NSDictionary<NSString *, NSArray<NSDictionary *> *> *devicesInfo =
      [[AudioSessionManager sharedInstance] devicesInfo];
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
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return Err(notCurrentRuntimeError());
  }

  NSError *error = nil;
  NSString *deviceUID = deviceId.has_value() ? toNSString(*deviceId) : nil;
  if (![[AudioSessionManager sharedInstance] setInputDevice:deviceUID error:&error]) {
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
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return Err(notCurrentRuntimeError());
  }

  NotificationRegistry *registry = [NotificationRegistry sharedInstance];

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
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return Err(notCurrentRuntimeError());
  }

  NotificationRegistry *registry = [NotificationRegistry sharedInstance];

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
  const auto use = lease_->lockIfCurrent();
  if (!use) {
    return Err(notCurrentRuntimeError());
  }

  NotificationRegistry *registry = [NotificationRegistry sharedInstance];

  NSString *notificationKey = toNSString(key);
  __block BOOL isActive = NO;
  runOnMainThread(^{ isActive = [registry isNotificationActiveWithKey:notificationKey]; });
  return Ok(static_cast<bool>(isActive));
}

} // namespace audioapi
