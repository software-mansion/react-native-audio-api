#import <React/RCTBridge+Private.h>
#import <audioapi/ios/AudioAPIModule.h>

#ifdef RCT_NEW_ARCH_ENABLED
#import <React/RCTCallInvoker.h>
#endif // RCT_NEW_ARCH_ENABLED
#import <audioapi/AudioAPIRuntime.h>
#import <audioapi/ios/system/AudioPermissions.h>
#import <audioapi/ios/system/IOSAudioSystem.h>
#define LOG_MODULE AudioAPIModule
#import <audioapi/ios/utils/Log.h>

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

namespace {

NSString *const PermissionErrorCode = @"E_PERMISSION";

/// @param status what an `AudioPermissions` call returned, nullopt when it failed.
void settlePermission(
    std::optional<PermissionStatus> status,
    NSError *error,
    RCTPromiseResolveBlock resolve,
    RCTPromiseRejectBlock reject)
{
  if (!status) {
    reject(PermissionErrorCode, error.localizedDescription, error);
    return;
  }
  switch (*status) {
    case PermissionStatus::Granted:
      resolve(@"Granted");
      return;
    case PermissionStatus::Denied:
      resolve(@"Denied");
      return;
    case PermissionStatus::Undetermined:
      resolve(@"Undetermined");
      return;
  }
}

} // namespace

@implementation AudioAPIModule {
  std::unique_ptr<AudioAPIRuntime> _audioAPI;
}

@synthesize bridge = _bridge;
#if defined(RCT_NEW_ARCH_ENABLED)
@synthesize callInvoker = _callInvoker;
@synthesize moduleRegistry = _moduleRegistry;
#endif // defined(RCT_NEW_ARCH_ENABLED)

RCT_EXPORT_MODULE(AudioAPIModule);

- (void)invalidate
{
  _audioAPI.reset();
}

- (dispatch_queue_t)methodQueue
{
  return dispatch_queue_create("com.swmansion.audioapi.MainModuleQueue", DISPATCH_QUEUE_SERIAL);
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(install)
{
  auto *jsiRuntime = reinterpret_cast<facebook::jsi::Runtime *>(self.bridge.runtime);

#if defined(RCT_NEW_ARCH_ENABLED)
  auto jsCallInvoker = _callInvoker.callInvoker;
#else  // defined(RCT_NEW_ARCH_ENABLED)
  auto jsCallInvoker = self.bridge.jsCallInvoker;
#endif // defined(RCT_NEW_ARCH_ENABLED)

  assert(jsiRuntime != nullptr);

  _audioAPI = std::make_unique<AudioAPIRuntime>(
      *jsiRuntime,
      std::make_shared<ReactJsThreadInvoker>(jsCallInvoker),
      std::in_place_type<IOSAudioSystem>);
  _audioAPI->install();

  AUDIO_LOG_DEBUG("Installed JSI bindings");
  return @YES;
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
    requestRecordingPermissions : (RCTPromiseResolveBlock)resolve reject : (RCTPromiseRejectBlock)
        reject)
{
  // The request blocks its thread until the user answers the dialog.
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
    NSError *error = nil;
    auto status = [AudioPermissions requestRecordingPermissions:&error];
    settlePermission(status, error, resolve, reject);
  });
}

RCT_EXPORT_METHOD(
    checkRecordingPermissions : (RCTPromiseResolveBlock)resolve reject : (RCTPromiseRejectBlock)
        reject)
{
  NSError *error = nil;
  auto status = [AudioPermissions checkRecordingPermissions:&error];
  settlePermission(status, error, resolve, reject);
}

// MPNowPlayingInfoCenter and MPRemoteCommandCenter, which drive the iOS media controls, need no
// permission, so notifications are always granted.
RCT_EXPORT_METHOD(
    requestNotificationPermissions : (RCTPromiseResolveBlock)
        resolve reject : (RCTPromiseRejectBlock)reject)
{
  resolve(@"Granted");
}

RCT_EXPORT_METHOD(
    checkNotificationPermissions : (RCTPromiseResolveBlock)resolve reject : (RCTPromiseRejectBlock)
        reject)
{
  resolve(@"Granted");
}

#ifdef RCT_NEW_ARCH_ENABLED
- (std::shared_ptr<facebook::react::TurboModule>)getTurboModule:
    (const facebook::react::ObjCTurboModule::InitParams &)params
{
  return std::make_shared<facebook::react::NativeAudioAPIModuleSpecJSI>(params);
}
#endif // RCT_NEW_ARCH_ENABLED

@end
