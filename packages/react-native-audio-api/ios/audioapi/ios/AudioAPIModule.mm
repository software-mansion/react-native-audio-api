#import <React/RCTBridge+Private.h>
#import <audioapi/ios/AudioAPIModule.h>

#ifdef RCT_NEW_ARCH_ENABLED
#import <React/RCTCallInvoker.h>
#endif // RCT_NEW_ARCH_ENABLED
#import <audioapi/AudioAPIModuleInstaller.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioPermissions.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/SystemNotificationManager.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>
#define LOG_MODULE AudioAPIModule
#import <audioapi/ios/utils/Log.h>

#import <audioapi/core/inputs/ActiveRecorderHandle.h>
#import <audioapi/events/AudioEventHandlerRegistry.h>
#import <audioapi/react/ReactJsThreadInvoker.h>

using namespace audioapi;
using namespace facebook::react;

@interface RCTBridge (JSIRuntime)
- (void *)runtime;
@end

#if defined(RCT_NEW_ARCH_ENABLED)
// nothing
#else  // defined(RCT_NEW_ARCH_ENABLED)
@interface RCTBridge (RCTTurboModule)
- (std::shared_ptr<facebook::react::CallInvoker>)jsCallInvoker;
- (void)_tryAndHandleError:(dispatch_block_t)block;
@end
#endif // RCT_NEW_ARCH_ENABLED

/// The JS code of a failed permission call: Android uses the same two.
static NSString *permissionErrorCode(NSError *failure)
{
  return failure.code == AudioAPIErrorCodeRecordingDisabled ? @"E_RECORDER_DISABLED"
                                                            : @"E_PERMISSION_REQUEST";
}

@implementation AudioAPIModule {
  std::shared_ptr<AudioEventHandlerRegistry> _eventHandler;
}

- (void)handleSessionDeactivation
{
  [self.audioSessionManager markInactive];
  [self.audioEngine onSessionDeactivated];
}

#if defined(RCT_NEW_ARCH_ENABLED)
@synthesize callInvoker = _callInvoker;
@synthesize moduleRegistry = _moduleRegistry;
#endif // defined(RCT_NEW_ARCH_ENABLED)

RCT_EXPORT_MODULE(AudioAPIModule);

- (void)invalidate
{
  [self.audioEngine cleanup];
  [self.notificationManager cleanup];
  [self.audioSessionManager cleanup];
  [self.notificationRegistry cleanup];

  _eventHandler = nullptr;

  [super invalidate];
}

- (dispatch_queue_t)methodQueue
{
  return dispatch_queue_create("com.swmansion.audioapi.MainModuleQueue", DISPATCH_QUEUE_SERIAL);
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(install)
{
  self.audioSessionManager = [AudioSessionManager sharedInstance];
  self.audioEngine = [AudioEngine sharedInstance];
  self.notificationManager = [[SystemNotificationManager alloc] initWithAudioAPIModule:self];
  self.notificationRegistry = [[NotificationRegistry alloc] initWithAudioAPIModule:self];

  auto jsiRuntime = reinterpret_cast<facebook::jsi::Runtime *>(self.bridge.runtime);

#if defined(RCT_NEW_ARCH_ENABLED)
  auto jsCallInvoker = _callInvoker.callInvoker;
#else  // defined(RCT_NEW_ARCH_ENABLED)
  auto jsCallInvoker = self.bridge.jsCallInvoker;
#endif // defined(RCT_NEW_ARCH_ENABLED)

  assert(jsiRuntime != nullptr);

  auto jsInvoker = std::make_shared<audioapi::ReactJsThreadInvoker>(jsCallInvoker);
  _eventHandler = std::make_shared<AudioEventHandlerRegistry>(jsInvoker);

  audioapi::AudioAPIModuleInstaller::injectJSIBindings(jsiRuntime, jsInvoker, _eventHandler);

  AUDIO_LOG_DEBUG("Installed JSI bindings");
  return @YES;
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(getDevicePreferredSampleRate)
{
  return [self.audioSessionManager getDevicePreferredSampleRate];
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(getSystemVolume)
{
  return [self.audioSessionManager getSystemVolume];
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(isFfmpegEnabled)
{
#if RN_AUDIO_API_FFMPEG_ENABLED
  return @YES;
#else
  return @NO;
#endif
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(resolveAndroidReleaseAsset : (NSString *)assetPath)
{
  return NULL; //noop
}

RCT_EXPORT_METHOD(
    readAndroidReleaseAssetBytesAsBase64 : (NSString *)assetPath resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  reject(@"E_PLATFORM", @"readAndroidReleaseAssetBytesAsBase64 is only available on Android", nil);
}

RCT_EXPORT_METHOD(
    setAudioSessionActivity : (BOOL)enabled resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
    // Deactivating the session underneath a live recording would corrupt its output, so
    // the recording is finalized first
    if (!enabled) {
      ActiveRecorderHandle::global().stopAndReturnInfo();
    }

    NSError *error = nil;
    const BOOL managedSessionWasActive =
        self.audioSessionManager.shouldManageSession && self.audioSessionManager.isActive;
    auto success = [self.audioSessionManager setActive:enabled error:&error];

    if (!success) {
      NSError *failure = [AudioAPIError sessionActivityChangeFailed:error];
      reject(@"SessionActivationError", [AudioAPIError messageOf:failure], failure);
      return;
    }

    if (!enabled && managedSessionWasActive) {
      if ([NSThread isMainThread]) {
        [self handleSessionDeactivation];
      } else {
        dispatch_sync(dispatch_get_main_queue(), ^{ [self handleSessionDeactivation]; });
      }
    }

    resolve(nil);
  });
}

RCT_EXPORT_METHOD(setSystemOptions : (NSDictionary *)ios android : (NSDictionary *)android)
{
  if (!self.audioSessionManager.shouldManageSession) {
    [self.audioSessionManager setShouldManageSession:true];
  }

  // The Android options configure Android's audio mode and have no iOS counterpart.
  NSNumber *notifyOthersOnDeactivation = ios[@"notifyOthersOnDeactivation"];

  [self.audioSessionManager setAudioSessionOptions:ios[@"category"] ?: @""
                                              mode:ios[@"mode"] ?: @""
                                           options:ios[@"options"] ?: @[]
                                      allowHaptics:[ios[@"allowHaptics"] boolValue]
                        notifyOthersOnDeactivation:notifyOthersOnDeactivation == nil
                            ? YES
                            : [notifyOthersOnDeactivation boolValue]];
}

RCT_EXPORT_METHOD(observeAudioInterruptions : (NSString *)focusType enabled : (BOOL)enabled)
{
  [self.notificationManager observeAudioInterruptions:enabled];
}

RCT_EXPORT_METHOD(activelyReclaimSession : (BOOL)enabled)
{
  [self.notificationManager activelyReclaimSession:enabled];
}

RCT_EXPORT_METHOD(observeVolumeChanges : (BOOL)enabled)
{
  [self.notificationManager observeVolumeChanges:(BOOL)enabled];
}

RCT_EXPORT_METHOD(
    requestRecordingPermissions : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  [AudioPermissions requestRecordingPermissions:^(AudioPermissionStatus status, NSError *failure) {
    if (failure != nil) {
      reject(permissionErrorCode(failure), failure.localizedDescription, failure);
    } else {
      resolve(status);
    }
  }];
}

RCT_EXPORT_METHOD(
    checkRecordingPermissions : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  NSError *failure = nil;
  AudioPermissionStatus status = [AudioPermissions checkRecordingPermissions:&failure];
  if (failure != nil) {
    reject(permissionErrorCode(failure), failure.localizedDescription, failure);
  } else {
    resolve(status);
  }
}

RCT_EXPORT_METHOD(
    requestNotificationPermissions : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  // iOS doesn't require explicit notification permissions for media controls
  // MPNowPlayingInfoCenter and MPRemoteCommandCenter work without permissions
  // Return 'Granted' to match the spec interface
  resolve(@"Granted");
}

RCT_EXPORT_METHOD(
    checkNotificationPermissions : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  // iOS doesn't require explicit notification permissions for media controls
  // Return 'Granted' to match the spec interface
  resolve(@"Granted");
}

RCT_EXPORT_METHOD(
    getDevicesInfo : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
    resolve([self.audioSessionManager devicesInfo]);
  });
}

RCT_EXPORT_METHOD(
    setInputDevice : (NSString *)deviceId resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
    NSError *failure = nil;
    if ([self.audioSessionManager setInputDevice:deviceId error:&failure]) {
      resolve(nil);
    } else {
      reject(@"E_INPUT_DEVICE", [AudioAPIError messageOf:failure], failure);
    }
  });
}

/// Android-only: iOS routes communication through the audio session, so the request is
/// accepted and ignored, like the Android-only fields of setSystemOptions.
RCT_EXPORT_METHOD(
    setCommunicationDevice : (NSString *)device resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  resolve(nil);
}

/// Android-only: resolves with null, there is no selected communication device on iOS.
RCT_EXPORT_METHOD(
    getCommunicationDevice : (RCTPromiseResolveBlock)resolve reject : (RCTPromiseRejectBlock)reject)
{
  resolve(nil);
}

RCT_EXPORT_METHOD(disableSessionManagement)
{
  [self.audioSessionManager disableSessionManagement];
}

// New notification system methods
RCT_EXPORT_METHOD(
    showNotification : (NSString *)type key : (NSString *)key options : (NSDictionary *)
        options resolve : (RCTPromiseResolveBlock)resolve reject : (RCTPromiseRejectBlock)reject)
{
  [self.notificationRegistry
      showNotificationWithType:type
                           key:key
                       options:options
                    completion:^(NSError *failure) {
                      if (failure == nil) {
                        resolve(nil);
                      } else {
                        reject(@"E_NOTIFICATION", failure.localizedDescription, failure);
                      }
                    }];
}

RCT_EXPORT_METHOD(
    hideNotification : (NSString *)key resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  [self.notificationRegistry
      hideNotificationWithKey:key
                   completion:^(NSError *failure) {
                     if (failure == nil) {
                       resolve(nil);
                     } else {
                       reject(@"E_NOTIFICATION", failure.localizedDescription, failure);
                     }
                   }];
}

RCT_EXPORT_METHOD(
    isNotificationActive : (NSString *)key resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  [self.notificationRegistry
      isNotificationActiveWithKey:key
                       completion:^(BOOL isActive) { resolve(@(isActive)); }];
}

#ifdef RCT_NEW_ARCH_ENABLED
- (std::shared_ptr<facebook::react::TurboModule>)getTurboModule:
    (const facebook::react::ObjCTurboModule::InitParams &)params
{
  return std::make_shared<facebook::react::NativeAudioAPIModuleSpecJSI>(params);
}
#endif // RCT_NEW_ARCH_ENABLED

- (void)invokeHandlerWithEventName:(audioapi::AudioEvent)eventName
                           payload:(audioapi::AudioEventPayload)payload
{
  if (_eventHandler == nullptr) {
    return;
  }

  _eventHandler->dispatchEvent(eventName, audioapi::kBroadcastListenerId, std::move(payload));
}

@end
