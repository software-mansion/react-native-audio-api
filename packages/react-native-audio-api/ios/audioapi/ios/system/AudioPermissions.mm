#import <AVFAudio/AVFAudio.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioPermissions.h>

AudioPermissionStatus const AudioPermissionStatusUndetermined = @"Undetermined";
AudioPermissionStatus const AudioPermissionStatusGranted = @"Granted";
AudioPermissionStatus const AudioPermissionStatusDenied = @"Denied";

@implementation AudioPermissions

#ifdef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
+ (void)requestRecordingPermissions:
    (void (^)(AudioPermissionStatus _Nullable status, NSError *_Nullable error))completion
{
  completion(nil, [AudioAPIError errorWithCode:AudioAPIErrorCodeRecordingDisabled]);
}

+ (AudioPermissionStatus)checkRecordingPermissions:(NSError **)error
{
  [AudioAPIError fail:error with:[AudioAPIError errorWithCode:AudioAPIErrorCodeRecordingDisabled]];
  return nil;
}
#else
+ (void)requestRecordingPermissions:
    (void (^)(AudioPermissionStatus _Nullable status, NSError *_Nullable error))completion
{
  if ([self microphoneUsageDescription] == nil) {
    completion(
        nil, [AudioAPIError errorWithCode:AudioAPIErrorCodeMicrophoneUsageDescriptionMissing]);
    return;
  }

  void (^onAnswer)(BOOL) = ^(BOOL granted) {
    completion(granted ? AudioPermissionStatusGranted : AudioPermissionStatusDenied, nil);
  };

  // NOLINTNEXTLINE(readability-redundant-nested-if) -- @available must be the whole condition
  if ([self usesAudioApplication]) {
    if (@available(iOS 17.0, *)) {
      [AVAudioApplication requestRecordPermissionWithCompletionHandler:onAnswer];
      return;
    }
  }

  [[AVAudioSession sharedInstance] requestRecordPermission:onAnswer];
}

+ (AudioPermissionStatus)checkRecordingPermissions:(NSError **)error
{
  return [self recordingPermissionStatus];
}

+ (AudioPermissionStatus)recordingPermissionStatus
{
  // NOLINTNEXTLINE(readability-redundant-nested-if) -- @available must be the whole condition
  if ([self usesAudioApplication]) {
    if (@available(iOS 17.0, *)) {
      switch ([[AVAudioApplication sharedInstance] recordPermission]) {
        case AVAudioApplicationRecordPermissionGranted:
          return AudioPermissionStatusGranted;
        case AVAudioApplicationRecordPermissionDenied:
          return AudioPermissionStatusDenied;
        default:
          return AudioPermissionStatusUndetermined;
      }
    }
  }

  switch ([[AVAudioSession sharedInstance] recordPermission]) {
    case AVAudioSessionRecordPermissionGranted:
      return AudioPermissionStatusGranted;
    case AVAudioSessionRecordPermissionDenied:
      return AudioPermissionStatusDenied;
    default:
      return AudioPermissionStatusUndetermined;
  }
}

+ (nullable NSString *)microphoneUsageDescription
{
  return [[NSBundle mainBundle] objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"];
}

/// AVAudioApplication on iOS 17+ devices; the simulator keeps AVAudioSession.
+ (BOOL)usesAudioApplication
{
#if TARGET_OS_SIMULATOR
  return NO;
#else
  if (@available(iOS 17.0, *)) {
    return YES;
  }
  return NO;
#endif
}
#endif

@end
