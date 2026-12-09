#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/utils/IOSUtils.h>

NSErrorDomain const AudioAPIErrorDomain = @"AudioAPIErrorDomain";

@implementation AudioAPIError

+ (NSError *)engineHasNoGraph
{
  return [self createErrorWithCode:AudioAPIErrorCodeEngineHasNoGraph systemError:nil];
}

+ (NSError *)sessionActivationFailed:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodeSessionActivationFailed
                      sessionError:systemError];
}

+ (NSError *)sessionActivityChangeFailed:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodeSessionActivityChangeFailed
                      sessionError:systemError];
}

+ (NSError *)inputFormatUnavailable
{
  return [self createErrorWithCode:AudioAPIErrorCodeInputFormatUnavailable systemError:nil];
}

+ (NSError *)engineStartFailed:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodeEngineStartFailed systemError:systemError];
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
  NSString *description =
      [NSString stringWithFormat:@"%@: %@",
                                 [self getDescriptionOf:AudioAPIErrorCodeInputDeviceNotFound],
                                 deviceId];
  return [self createErrorWithCode:AudioAPIErrorCodeInputDeviceNotFound
                       description:description
                       systemError:nil];
}

+ (NSError *)preferredInputRejected:(NSError *)systemError
{
  return [self createErrorWithCode:AudioAPIErrorCodePreferredInputRejected
                      sessionError:systemError];
}

+ (NSError *)systemInvalidated
{
  return [self createErrorWithCode:AudioAPIErrorCodeSystemInvalidated systemError:nil];
}

+ (NSError *)notificationShowFailed
{
  return [self createErrorWithCode:AudioAPIErrorCodeNotificationShowFailed systemError:nil];
}

+ (NSError *)notificationHideFailed
{
  return [self createErrorWithCode:AudioAPIErrorCodeNotificationHideFailed systemError:nil];
}

+ (void)fail:(NSError **)outError with:(NSError *)failure
{
  NSLog(@"%@", [self describe:failure]);

  if (outError != nil) {
    *outError = failure;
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

+ (audioapi::SystemError)toSystemError:(NSError *)error
{
  audioapi::SystemError systemError{.message = audioapi::toStdString(error.localizedDescription)};
  NSError *nativeError = error.userInfo[NSUnderlyingErrorKey];
  if (nativeError != nil) {
    systemError.nativeError = audioapi::NativeErrorInfo{
        .code = nativeError.code,
        .domain = audioapi::toStdString(nativeError.domain),
        .description = audioapi::toStdString(nativeError.description),
    };
  }
  return systemError;
}

+ (NSError *)createErrorWithCode:(AudioAPIErrorCode)code systemError:(NSError *)systemError
{
  return [self createErrorWithCode:code
                       description:[self getDescriptionOf:code]
                       systemError:systemError];
}

/// The description names AVAudioSession's error, e.g. `[IsBusy] … code: 560030580`.
+ (NSError *)createErrorWithCode:(AudioAPIErrorCode)code sessionError:(NSError *)sessionError
{
  NSString *description = [self getDescriptionOf:code];
  if (sessionError != nil) {
    description = [NSString stringWithFormat:@"[%@] %@, code: %ld",
                                             [self nameOfSessionErrorCode:sessionError.code],
                                             description,
                                             (long)sessionError.code];
  }
  return [self createErrorWithCode:code description:description systemError:sessionError];
}

+ (NSError *)createErrorWithCode:(AudioAPIErrorCode)code
                     description:(NSString *)description
                     systemError:(NSError *)systemError
{
  NSMutableDictionary *userInfo = [@{NSLocalizedDescriptionKey : description} mutableCopy];

  if (systemError != nil) {
    userInfo[NSUnderlyingErrorKey] = systemError;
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
    case AudioAPIErrorCodeRecordingDisabled:
      return @"Recording is unavailable: react-native-audio-api was built with \"disableAudioRecorder\": true.";
    case AudioAPIErrorCodeMicrophoneUsageDescriptionMissing:
      return @"There is no NSMicrophoneUsageDescription entry in info.plist file. App cannot access microphone without it.";
    case AudioAPIErrorCodeInputDeviceNotFound:
      return @"Input device not found";
    case AudioAPIErrorCodePreferredInputRejected:
      return @"Audio session rejected the preferred input";
    case AudioAPIErrorCodeSystemInvalidated:
      return @"The audio system has been invalidated";
    case AudioAPIErrorCodeNotificationShowFailed:
      return @"Failed to show notification";
    case AudioAPIErrorCodeNotificationHideFailed:
      return @"Failed to hide notification";
  }
}

/// The `AVAudioSessionErrorCode` case `code` is.
+ (NSString *)nameOfSessionErrorCode:(NSInteger)code
{
  switch (code) {
    case 0:
      return @"NoError";
    case -50:
      return @"BadParam";
    case 1836282486:
      return @"MediaServicesFailed";
    case 560030580:
      return @"IsBusy";
    case 560161140:
      return @"IncompatibleCategory";
    case 560557684:
      return @"CannotInterruptOthers";
    case 1701737535:
      return @"MissingEntitlement";
    case 1936290409:
      return @"SiriIsRecording";
    case 561015905:
      return @"CannotStartPlaying";
    case 561145187:
      return @"CannotStartRecording";
    case 561017449:
      return @"InsufficientPriority";
    case 561145203:
      return @"ResourceNotAvailable";
    case 2003329396:
      return @"Unspecified";
    case 561210739:
      return @"ExpiredSession";
    case 1768841571:
      return @"SessionNotActive";
    default:
      return @"Unknown";
  }
}

@end
