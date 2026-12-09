#import <AVFAudio/AVFAudio.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioPermissions.h>

@implementation AudioPermissions

#ifdef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
+ (std::optional<audioapi::PermissionStatus>)requestRecordingPermissions:(NSError **)error
{
  [AudioAPIError fail:error with:[AudioAPIError recordingDisabled]];
  return std::nullopt;
}

+ (std::optional<audioapi::PermissionStatus>)checkRecordingPermissions:(NSError **)error
{
  [AudioAPIError fail:error with:[AudioAPIError recordingDisabled]];
  return std::nullopt;
}
#else
+ (std::optional<audioapi::PermissionStatus>)requestRecordingPermissions:(NSError **)error
{
  if ([self microphoneUsageDescriptionValue] == nil) {
    [AudioAPIError fail:error with:[AudioAPIError microphoneUsageDescriptionMissing]];
    return std::nullopt;
  }

  __block auto result = audioapi::PermissionStatus::Denied;
  dispatch_semaphore_t sem = dispatch_semaphore_create(0);

  [self requestSystemRecordPermission:^(BOOL granted) {
    result = granted ? audioapi::PermissionStatus::Granted : audioapi::PermissionStatus::Denied;
    dispatch_semaphore_signal(sem);
  }];

  dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
  return result;
}

+ (std::optional<audioapi::PermissionStatus>)checkRecordingPermissions:(NSError **)error
{
  return [self checkRecordingPermissions];
}

+ (audioapi::PermissionStatus)checkRecordingPermissions
{
  return [self permissionStatusFrom:[self currentRecordPermissionStatus]];
}

+ (id)microphoneUsageDescriptionValue
{
  return [[NSBundle mainBundle] objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"];
}

+ (bool)usesAudioApplicationRecordPermissionAPI
{
#if TARGET_OS_SIMULATOR
  return false;
#else
  if (@available(iOS 17.0, *)) {
    return true;
  }

  return false;
#endif
}

+ (void)requestSystemRecordPermission:(void (^)(BOOL granted))completion
{
  if ([self usesAudioApplicationRecordPermissionAPI]) {
    if (@available(iOS 17.0, *)) {
      [AVAudioApplication requestRecordPermissionWithCompletionHandler:completion];
      return;
    }
  }

  [[AVAudioSession sharedInstance] requestRecordPermission:completion];
}

+ (NSInteger)currentRecordPermissionStatus
{
  if ([self usesAudioApplicationRecordPermissionAPI]) {
    if (@available(iOS 17.0, *)) {
      return [[AVAudioApplication sharedInstance] recordPermission];
    }
  }

  return [[AVAudioSession sharedInstance] recordPermission];
}

+ (audioapi::PermissionStatus)permissionStatusFrom:(NSInteger)status
{
  using audioapi::PermissionStatus;
  if ([self usesAudioApplicationRecordPermissionAPI]) {
    switch (status) {
      case AVAudioApplicationRecordPermissionGranted:
        return PermissionStatus::Granted;
      case AVAudioApplicationRecordPermissionDenied:
        return PermissionStatus::Denied;
      default:
        return PermissionStatus::Undetermined;
    }
  }

  switch (status) {
    case AVAudioSessionRecordPermissionGranted:
      return PermissionStatus::Granted;
    case AVAudioSessionRecordPermissionDenied:
      return PermissionStatus::Denied;
    default:
      return PermissionStatus::Undetermined;
  }
}
#endif

@end
