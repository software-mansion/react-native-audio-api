#import <AVFoundation/AVFoundation.h>
#import <audioapi/ios/system/AudioAPIError.h>
#define LOG_MODULE AudioAPIError
#import <audioapi/ios/utils/Log.h>

NSErrorDomain const AudioAPIErrorDomain = @"AudioAPIErrorDomain";

/// The name of an AVAudioSession error code, or nil for a code it does not define.
static NSString *nameOfSessionErrorCode(NSInteger code)
{
  switch (code) {
    case AVAudioSessionErrorCodeMediaServicesFailed:
      return @"MediaServicesFailed";
    case AVAudioSessionErrorCodeIsBusy:
      return @"IsBusy";
    case AVAudioSessionErrorCodeIncompatibleCategory:
      return @"IncompatibleCategory";
    case AVAudioSessionErrorCodeCannotInterruptOthers:
      return @"CannotInterruptOthers";
    case AVAudioSessionErrorCodeMissingEntitlement:
      return @"MissingEntitlement";
    case AVAudioSessionErrorCodeSiriIsRecording:
      return @"SiriIsRecording";
    case AVAudioSessionErrorCodeCannotStartPlaying:
      return @"CannotStartPlaying";
    case AVAudioSessionErrorCodeCannotStartRecording:
      return @"CannotStartRecording";
    case AVAudioSessionErrorCodeBadParam:
      return @"BadParam";
    case AVAudioSessionErrorCodeInsufficientPriority:
      return @"InsufficientPriority";
    case AVAudioSessionErrorCodeResourceNotAvailable:
      return @"ResourceNotAvailable";
    case AVAudioSessionErrorCodeUnspecified:
      return @"Unspecified";
    case AVAudioSessionErrorCodeExpiredSession:
      return @"ExpiredSession";
    case AVAudioSessionErrorCodeSessionNotActive:
      return @"SessionNotActive";
    default:
      return nil;
  }
}

@implementation AudioAPIError

+ (NSError *)engineHasNoGraph
{
  return [self createErrorWithCode:AudioAPIErrorCodeEngineHasNoGraph systemError:nil];
}

+ (NSError *)sessionActivationFailed:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodeSessionActivationFailed
                       systemError:systemError];
}

+ (NSError *)sessionActivityChangeFailed:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodeSessionActivityChangeFailed
                       systemError:systemError];
}

+ (NSError *)inputFormatUnavailable
{
  return [self createErrorWithCode:AudioAPIErrorCodeInputFormatUnavailable systemError:nil];
}

+ (NSError *)engineStartFailed:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodeEngineStartFailed systemError:systemError];
}

+ (NSError *)voiceProcessingChangeFailed:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodeVoiceProcessingChangeFailed
                       systemError:systemError];
}

+ (NSError *)recordingDisabled
{
  return [self createErrorWithCode:AudioAPIErrorCodeRecordingDisabled systemError:nil];
}

+ (NSError *)microphoneUsageDescriptionMissing
{
  return [self createErrorWithCode:AudioAPIErrorCodeMicrophoneUsageDescriptionMissing
                       systemError:nil];
}

+ (NSError *)inputDeviceNotFound:(NSString *)deviceId
{
  return [self createErrorWithCode:AudioAPIErrorCodeInputDeviceNotFound
                            detail:deviceId
                       systemError:nil];
}

+ (NSError *)preferredInputRejected:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodePreferredInputRejected systemError:systemError];
}

+ (NSError *)notificationKeyMissing
{
  return [self createErrorWithCode:AudioAPIErrorCodeNotificationKeyMissing systemError:nil];
}

+ (NSError *)notificationTypeMissing:(NSString *)key
{
  return [self createErrorWithCode:AudioAPIErrorCodeNotificationTypeMissing
                            detail:key
                       systemError:nil];
}

+ (NSError *)notificationTypeUnknown:(NSString *)type
{
  return [self createErrorWithCode:AudioAPIErrorCodeNotificationTypeUnknown
                            detail:type
                       systemError:nil];
}

+ (NSError *)notificationShowFailed:(NSString *)key
{
  return [self createErrorWithCode:AudioAPIErrorCodeNotificationShowFailed
                            detail:key
                       systemError:nil];
}

+ (NSError *)notificationHideFailed:(NSString *)key
{
  return [self createErrorWithCode:AudioAPIErrorCodeNotificationHideFailed
                            detail:key
                       systemError:nil];
}

+ (void)fail:(NSError **)outError with:(NSError *)failure
{
  AUDIO_LOG_ERROR("%{public}@", [self describe:failure]);

  if (outError != nil) {
    *outError = failure;
  }
}

+ (NSString *)messageOf:(NSError *)failure
{
  NSError *systemError = failure.userInfo[NSUnderlyingErrorKey];
  NSString *name = systemError != nil ? nameOfSessionErrorCode(systemError.code) : nil;
  if (name == nil) {
    return failure.localizedDescription;
  }
  return [NSString stringWithFormat:@"[%@] %@, code: %ld",
                                    name,
                                    failure.localizedDescription,
                                    (long)systemError.code];
}

+ (NSString *)codeOf:(NSError *)failure
{
  switch (failure.code) {
    case AudioAPIErrorCodeSessionActivityChangeFailed:
      return @"SessionActivationError";
    case AudioAPIErrorCodeInputDeviceNotFound:
    case AudioAPIErrorCodePreferredInputRejected:
      return @"E_INPUT_DEVICE";
    case AudioAPIErrorCodeRecordingDisabled:
      return @"E_RECORDER_DISABLED";
    case AudioAPIErrorCodeMicrophoneUsageDescriptionMissing:
      return @"E_PERMISSION_REQUEST";
    case AudioAPIErrorCodeNotificationKeyMissing:
    case AudioAPIErrorCodeNotificationTypeMissing:
    case AudioAPIErrorCodeNotificationTypeUnknown:
    case AudioAPIErrorCodeNotificationShowFailed:
    case AudioAPIErrorCodeNotificationHideFailed:
      return @"E_NOTIFICATION";
    default:
      return @"E_AUDIO_API";
  }
}

+ (NSString *)describe:(NSError *)error
{
  NSMutableString *description = [NSMutableString string];
  for (NSError *cause = error; cause != nil; cause = cause.underlyingErrors.firstObject) {
    if (description.length > 0) {
      [description appendString:@" <- "];
    }
    [description
        appendFormat:@"%@ %@: %@", cause.domain, @(cause.code), cause.localizedDescription];
  }
  return description;
}

+ (NSError *)createErrorWithCode:(AudioAPIErrorCode)code systemError:(NSError *)systemError
{
  return [self createErrorWithCode:code detail:nil systemError:systemError];
}

/// @param detail What the failure concerns (a key, a device id), appended to the description.
+ (NSError *)createErrorWithCode:(AudioAPIErrorCode)code
                          detail:(NSString *)detail
                     systemError:(NSError *)systemError
{
  NSString *description = [self getDescriptionOf:code];
  if (detail != nil) {
    description = [NSString stringWithFormat:@"%@: %@", description, detail];
  }
  NSMutableDictionary *userInfo = [@{NSLocalizedDescriptionKey : description} mutableCopy];

  if (systemError != nil) {
    userInfo[NSUnderlyingErrorKey] = systemError;
    userInfo[@"meta"] = [self getNativeMetadataOf:systemError];
  }

  return [NSError errorWithDomain:AudioAPIErrorDomain code:code userInfo:userInfo];
}

+ (NSString *)getDescriptionOf:(AudioAPIErrorCode)code
{
  switch (code) {
    case AudioAPIErrorCodeEngineHasNoGraph:
      return @"Audio engine has no nodes to start";
    case AudioAPIErrorCodeSessionActivationFailed:
      return @"Audio session could not be activated";
    case AudioAPIErrorCodeSessionActivityChangeFailed:
      return @"Failed to set audio session active state";
    case AudioAPIErrorCodeInputFormatUnavailable:
      return @"Audio input node could not be materialized: missing live input format";
    case AudioAPIErrorCodeEngineStartFailed:
      return @"Audio engine could not be started";
    case AudioAPIErrorCodeVoiceProcessingChangeFailed:
      return @"Voice processing on the audio input could not be changed";
    case AudioAPIErrorCodeRecordingDisabled:
      return @"Recording is unavailable: react-native-audio-api was built with \"disableAudioRecorder\": true.";
    case AudioAPIErrorCodeMicrophoneUsageDescriptionMissing:
      return @"There is no NSMicrophoneUsageDescription entry in info.plist file. App cannot access microphone without it.";
    case AudioAPIErrorCodeInputDeviceNotFound:
      return @"Input device not found";
    case AudioAPIErrorCodePreferredInputRejected:
      return @"Audio session rejected the preferred input";
    case AudioAPIErrorCodeNotificationKeyMissing:
      return @"Notification key is required";
    case AudioAPIErrorCodeNotificationTypeMissing:
      return @"Type is required for a new notification";
    case AudioAPIErrorCodeNotificationTypeUnknown:
      return @"Unknown notification type";
    case AudioAPIErrorCodeNotificationShowFailed:
      return @"Failed to show notification";
    case AudioAPIErrorCodeNotificationHideFailed:
      return @"Failed to hide notification";
  }
}

// A rejection built from an error with a system error carries these keys to JS as `userInfo.meta`.
+ (NSDictionary<NSString *, id> *)getNativeMetadataOf:(NSError *)error
{
  return @{
    @"nativeCode" : @(error.code),
    @"nativeDomain" : error.domain,
    @"nativeDesc" : error.description,
  };
}

@end
