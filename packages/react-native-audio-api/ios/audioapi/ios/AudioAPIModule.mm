#import <React/RCTBridge+Private.h>
#import <audioapi/ios/AudioAPIModule.h>

#ifdef RCT_NEW_ARCH_ENABLED
#import <React/RCTCallInvoker.h>
#endif // RCT_NEW_ARCH_ENABLED
#import <audioapi/AudioAPIModuleInstaller.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioSystem.h>
#define LOG_MODULE AudioAPIModule
#import <audioapi/ios/utils/Log.h>

#import <audioapi/events/AudioEventHandlerRegistry.h>
#import <audioapi/react/ReactJsThreadInvoker.h>

#include <mutex>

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

/// Settles a promise whose native call reports only success or an error.
static void settle(NSError *failure, RCTPromiseResolveBlock resolve, RCTPromiseRejectBlock reject)
{
  if (failure == nil) {
    resolve(nil);
  } else {
    reject([AudioAPIError codeOf:failure], [AudioAPIError messageOf:failure], failure);
  }
}

/// On a reload React Native can run the old module's `invalidate` after the new module's
/// `install`, so only the module whose install is live cleans up. The mutex also keeps the two
/// from running at once, which `AudioSystem` leaves to its host.
static std::mutex liveModuleMutex;
static __weak AudioAPIModule *liveModule = nil;

@implementation AudioAPIModule {
  std::shared_ptr<AudioEventHandlerRegistry> _eventHandler;
}

#if defined(RCT_NEW_ARCH_ENABLED)
@synthesize callInvoker = _callInvoker;
@synthesize moduleRegistry = _moduleRegistry;
#endif // defined(RCT_NEW_ARCH_ENABLED)

RCT_EXPORT_MODULE(AudioAPIModule);

- (void)invalidate
{
  {
    std::scoped_lock lock(liveModuleMutex);
    if (liveModule == self) {
      [AudioSystem cleanup];
      liveModule = nil;
    }
  }

  _eventHandler = nullptr;

  [super invalidate];
}

- (dispatch_queue_t)methodQueue
{
  return dispatch_queue_create("com.swmansion.audioapi.MainModuleQueue", DISPATCH_QUEUE_SERIAL);
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(install)
{
  {
    std::scoped_lock lock(liveModuleMutex);
    [AudioSystem initializeWithModule:self];
    liveModule = self;
  }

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
  return [AudioSystem devicePreferredSampleRate];
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(getSystemVolume)
{
  return [AudioSystem systemVolume];
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(isFfmpegEnabled)
{
#if RN_AUDIO_API_FFMPEG_ENABLED
  return @YES;
#else
  return @NO;
#endif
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
  [AudioSystem setSessionActivity:enabled
                       completion:^(NSError *failure) { settle(failure, resolve, reject); }];
}

RCT_EXPORT_METHOD(setSystemOptions : (NSDictionary *)ios android : (NSDictionary *)android)
{
  // The Android options configure Android's audio mode and have no iOS counterpart.
  NSNumber *notifyOthersOnDeactivation = ios[@"notifyOthersOnDeactivation"];

  [AudioSystem setSessionCategory:ios[@"category"] ?: @""
                             mode:ios[@"mode"] ?: @""
                          options:ios[@"options"] ?: @[]
                     allowHaptics:[ios[@"allowHaptics"] boolValue]
       notifyOthersOnDeactivation:notifyOthersOnDeactivation == nil
           ? YES
           : [notifyOthersOnDeactivation boolValue]];
}

RCT_EXPORT_METHOD(observeAudioInterruptions : (NSString *)focusType enabled : (BOOL)enabled)
{
  [AudioSystem observeAudioInterruptions:enabled];
}

RCT_EXPORT_METHOD(activelyReclaimSession : (BOOL)enabled)
{
  [AudioSystem activelyReclaimSession:enabled];
}

RCT_EXPORT_METHOD(observeVolumeChanges : (BOOL)enabled)
{
  [AudioSystem observeVolumeChanges:enabled];
}

RCT_EXPORT_METHOD(
    requestRecordingPermissions : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  [AudioSystem requestRecordingPermissions:^(AudioPermissionStatus status, NSError *failure) {
    if (failure != nil) {
      reject([AudioAPIError codeOf:failure], [AudioAPIError messageOf:failure], failure);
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
  AudioPermissionStatus status = [AudioSystem checkRecordingPermissions:&failure];
  if (failure != nil) {
    reject([AudioAPIError codeOf:failure], [AudioAPIError messageOf:failure], failure);
  } else {
    resolve(status);
  }
}

RCT_EXPORT_METHOD(
    requestNotificationPermissions : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  resolve([AudioSystem notificationPermissionStatus]);
}

RCT_EXPORT_METHOD(
    checkNotificationPermissions : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  resolve([AudioSystem notificationPermissionStatus]);
}

RCT_EXPORT_METHOD(
    getDevicesInfo : (nonnull RCTPromiseResolveBlock)
        resolve reject : (nonnull RCTPromiseRejectBlock)reject)
{
  [AudioSystem getDevicesInfo:resolve];
}

RCT_EXPORT_METHOD(
    setInputDevice : (NSString *)deviceId resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  [AudioSystem setInputDevice:deviceId
                   completion:^(NSError *failure) { settle(failure, resolve, reject); }];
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
  [AudioSystem disableSessionManagement];
}

// New notification system methods
RCT_EXPORT_METHOD(
    showNotification : (NSString *)type key : (NSString *)key options : (NSDictionary *)
        options resolve : (RCTPromiseResolveBlock)resolve reject : (RCTPromiseRejectBlock)reject)
{
  [AudioSystem showNotificationWithType:type
                                    key:key
                                options:options
                             completion:^(NSError *failure) { settle(failure, resolve, reject); }];
}

RCT_EXPORT_METHOD(
    hideNotification : (NSString *)key resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  [AudioSystem hideNotificationWithKey:key
                            completion:^(NSError *failure) { settle(failure, resolve, reject); }];
}

RCT_EXPORT_METHOD(
    isNotificationActive : (NSString *)key resolve : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  [AudioSystem isNotificationActiveWithKey:key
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
