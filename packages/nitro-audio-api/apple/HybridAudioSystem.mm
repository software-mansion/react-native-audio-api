#import <Foundation/Foundation.h>

#include <NitroAudioAPI/HybridAudioSystem.hpp>
#import "NitroAudioAPIHost.h"

#import <audioapi/core/inputs/ActiveRecorderHandle.h>
#import <audioapi/ios/AudioAPIHost.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/SystemNotificationManager.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>

#include <exception>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace margelo::nitro::nitroaudioapi {

namespace {

AudioAPIHost *host()
{
  AudioAPIHost *current = NitroAudioAPICurrentHost();
  if (current == nil) {
    throw std::runtime_error(
        "The audio API is not installed: AudioAPIInstaller.install() has not run.");
  }
  return current;
}

NSString *toNSString(const std::string &value)
{
  return [NSString stringWithUTF8String:value.c_str()];
}

std::exception_ptr failure(NSString *message)
{
  return std::make_exception_ptr(std::runtime_error(message.UTF8String ?: "Unknown error"));
}

/// Settles a Promise through the resolve/reject blocks `AudioSessionManager` takes.
template <typename TResult, typename Convert>
std::pair<AudioAPIResolveBlock, AudioAPIRejectBlock> settle(
    Promise<TResult> promise,
    Convert convert)
{
  AudioAPIResolveBlock resolve = ^(id result) { promise.resolve(convert(result)); };
  AudioAPIRejectBlock reject =
      ^(NSString *, NSString *message, NSError *) { promise.reject(failure(message)); };
  return {resolve, reject};
}

std::pair<AudioAPIResolveBlock, AudioAPIRejectBlock> settle(Promise<void> promise)
{
  AudioAPIResolveBlock resolve = ^(id) { promise.resolve(); };
  AudioAPIRejectBlock reject =
      ^(NSString *, NSString *message, NSError *) { promise.reject(failure(message)); };
  return {resolve, reject};
}

PermissionStatus toPermissionStatus(id status)
{
  if ([status isEqual:@"Granted"]) {
    return PermissionStatus::GRANTED;
  }
  if ([status isEqual:@"Denied"]) {
    return PermissionStatus::DENIED;
  }
  return PermissionStatus::UNDETERMINED;
}

std::vector<AudioDeviceInfo> toDeviceList(NSArray<NSDictionary *> *devices)
{
  std::vector<AudioDeviceInfo> list;
  for (NSDictionary *device in devices) {
    list.emplace_back(
        std::string([device[@"id"] UTF8String]),
        std::string([device[@"name"] UTF8String]),
        std::string([device[@"category"] UTF8String]));
  }
  return list;
}

NSString *toNSString(NotificationType type)
{
  switch (type) {
    case NotificationType::PLAYBACK:
      return @"playback";
    case NotificationType::RECORDING:
      return @"recording";
    case NotificationType::SIMPLE:
      return @"simple";
  }
}

NSDictionary *toNSDictionary(
    const std::unordered_map<std::string, std::variant<bool, std::string, double>> &options)
{
  NSMutableDictionary *dictionary = [NSMutableDictionary dictionaryWithCapacity:options.size()];
  for (const auto &[key, value] : options) {
    dictionary[toNSString(key)] = std::visit(
        [](const auto &entry) -> id {
          using Entry = std::decay_t<decltype(entry)>;
          if constexpr (std::is_same_v<Entry, std::string>) {
            return toNSString(entry);
          } else {
            return @(entry);
          }
        },
        value);
  }
  return dictionary;
}

NotificationOpResponse response(BOOL success, const char *error)
{
  return success ? NotificationOpResponse(true, std::nullopt)
                 : NotificationOpResponse(false, std::string(error));
}

} // namespace

double HybridAudioSystem::getDevicePreferredSampleRate()
{
  return [host().audioSessionManager getDevicePreferredSampleRate].doubleValue;
}

bool HybridAudioSystem::isFfmpegEnabled()
{
#if RN_AUDIO_API_FFMPEG_ENABLED
  return true;
#else
  return false;
#endif
}

Promise<void> HybridAudioSystem::setAudioSessionActivity(bool enabled)
{
  auto promise = Promise<void>::pending();
  AudioAPIHost *audioAPIHost = host();
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
    AudioSessionManager *sessionManager = audioAPIHost.audioSessionManager;
    // Deactivating the session underneath a live recording would corrupt its output, so the
    // recording is finalized first.
    if (!enabled) {
      audioapi::ActiveRecorderHandle::global().stopAndReturnInfo();
    }

    NSError *error = nil;
    const BOOL managedSessionWasActive =
        sessionManager.shouldManageSession && sessionManager.isActive;
    if (![sessionManager setActive:enabled error:&error]) {
      promise.reject(
          failure([AudioAPIError sessionActivityChangeFailed:error].localizedDescription));
      return;
    }

    if (!enabled && managedSessionWasActive) {
      dispatch_sync(dispatch_get_main_queue(), ^{ [audioAPIHost handleSessionDeactivation]; });
    }
    promise.resolve();
  });
  return promise;
}

void HybridAudioSystem::setSystemOptions(
    const IOSSessionOptions &ios,
    const AndroidSessionOptions & /*android: Android's audio mode has no iOS counterpart*/)
{
  AudioSessionManager *sessionManager = host().audioSessionManager;
  if (!sessionManager.shouldManageSession) {
    [sessionManager setShouldManageSession:true];
  }

  NSMutableArray<NSString *> *options = [NSMutableArray array];
  for (const auto &option : ios.options.value_or(std::vector<std::string>{})) {
    [options addObject:toNSString(option)];
  }
  [sessionManager setAudioSessionOptions:toNSString(ios.category.value_or(""))
                                    mode:toNSString(ios.mode.value_or(""))
                                 options:options
                            allowHaptics:ios.allowHaptics.value_or(false)
              notifyOthersOnDeactivation:ios.notifyOthersOnDeactivation.value_or(true)];
}

void HybridAudioSystem::disableSessionManagement()
{
  [host().audioSessionManager disableSessionManagement];
}

void HybridAudioSystem::observeAudioInterruptions(AudioFocusType /*focusType*/, bool enabled)
{
  [host().notificationManager observeAudioInterruptions:enabled];
}

void HybridAudioSystem::activelyReclaimSession(bool enabled)
{
  [host().notificationManager activelyReclaimSession:enabled];
}

void HybridAudioSystem::observeVolumeChanges(bool enabled)
{
  [host().notificationManager observeVolumeChanges:enabled];
}

double HybridAudioSystem::getSystemVolume()
{
  return [host().audioSessionManager getSystemVolume].doubleValue;
}

Promise<PermissionStatus> HybridAudioSystem::requestRecordingPermissions()
{
  auto promise = Promise<PermissionStatus>::pending();
  auto blocks = settle(promise, toPermissionStatus);
  AudioAPIResolveBlock resolve = blocks.first;
  AudioAPIRejectBlock reject = blocks.second;
  AudioSessionManager *sessionManager = host().audioSessionManager;
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
    [sessionManager requestRecordingPermissions:resolve reject:reject];
  });
  return promise;
}

Promise<PermissionStatus> HybridAudioSystem::checkRecordingPermissions()
{
  auto promise = Promise<PermissionStatus>::pending();
  auto blocks = settle(promise, toPermissionStatus);
  AudioAPIResolveBlock resolve = blocks.first;
  AudioAPIRejectBlock reject = blocks.second;
  [host().audioSessionManager checkRecordingPermissions:resolve reject:reject];
  return promise;
}

// MPNowPlayingInfoCenter and MPRemoteCommandCenter need no permission.
Promise<PermissionStatus> HybridAudioSystem::requestNotificationPermissions()
{
  return Promise<PermissionStatus>::resolved(PermissionStatus::GRANTED);
}

Promise<PermissionStatus> HybridAudioSystem::checkNotificationPermissions()
{
  return Promise<PermissionStatus>::resolved(PermissionStatus::GRANTED);
}

Promise<AudioDevicesInfo> HybridAudioSystem::getDevicesInfo()
{
  auto promise = Promise<AudioDevicesInfo>::pending();
  auto blocks = settle(promise, [](NSDictionary *info) {
    return AudioDevicesInfo(
        toDeviceList(info[@"availableInputs"]),
        toDeviceList(info[@"availableOutputs"]),
        toDeviceList(info[@"currentInputs"]),
        toDeviceList(info[@"currentOutputs"]));
  });
  AudioAPIResolveBlock resolve = blocks.first;
  AudioAPIRejectBlock reject = blocks.second;
  [host().audioSessionManager getDevicesInfo:resolve reject:reject];
  return promise;
}

Promise<void> HybridAudioSystem::setInputDevice(const std::optional<std::string> &deviceId)
{
  auto promise = Promise<void>::pending();
  auto blocks = settle(promise);
  AudioAPIResolveBlock resolve = blocks.first;
  AudioAPIRejectBlock reject = blocks.second;
  NSString *device = deviceId.has_value() ? toNSString(*deviceId) : nil;
  AudioSessionManager *sessionManager = host().audioSessionManager;
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
    [sessionManager setInputDevice:device resolve:resolve reject:reject];
  });
  return promise;
}

// Android-only: iOS routes communication through the audio session.
Promise<void> HybridAudioSystem::setCommunicationDevice(const std::string & /*device*/)
{
  return Promise<void>::resolved();
}

Promise<std::optional<AudioDeviceInfo>> HybridAudioSystem::getCommunicationDevice()
{
  return Promise<std::optional<AudioDeviceInfo>>::resolved(std::nullopt);
}

Promise<NotificationOpResponse> HybridAudioSystem::showNotification(
    NotificationType type,
    const std::string &key,
    const std::unordered_map<std::string, std::variant<bool, std::string, double>> &options)
{
  auto promise = Promise<NotificationOpResponse>::pending();
  [host().notificationRegistry
      showNotificationWithType:toNSString(type)
                           key:toNSString(key)
                       options:toNSDictionary(options)
                    completion:^(BOOL success) {
                      promise.resolve(response(success, "Failed to show notification"));
                    }];
  return promise;
}

Promise<NotificationOpResponse> HybridAudioSystem::hideNotification(const std::string &key)
{
  auto promise = Promise<NotificationOpResponse>::pending();
  [host().notificationRegistry
      hideNotificationWithKey:toNSString(key)
                   completion:^(BOOL success) {
                     promise.resolve(response(success, "Failed to hide notification"));
                   }];
  return promise;
}

Promise<bool> HybridAudioSystem::isNotificationActive(const std::string &key)
{
  auto promise = Promise<bool>::pending();
  [host().notificationRegistry isNotificationActiveWithKey:toNSString(key)
                                                completion:^(BOOL isActive) {
                                                  promise.resolve(static_cast<bool>(isActive));
                                                }];
  return promise;
}

} // namespace margelo::nitro::nitroaudioapi
