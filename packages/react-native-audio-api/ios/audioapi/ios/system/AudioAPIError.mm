#import <AVFoundation/AVFoundation.h>
#import <audioapi/ios/system/AudioAPIError.h>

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

+ (void)fail:(NSError **)outError with:(NSError *)failure
{
  NSLog(@"%@", [self describe:failure]);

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
  NSMutableDictionary *userInfo =
      [@{NSLocalizedDescriptionKey : [self getDescriptionOf:code]} mutableCopy];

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
  }
}

// A rejected `setAudioSessionActivity` carries these keys to JS as `userInfo.meta`.
+ (NSDictionary<NSString *, id> *)getNativeMetadataOf:(NSError *)error
{
  return @{
    @"nativeCode" : @(error.code),
    @"nativeDomain" : error.domain,
    @"nativeDesc" : error.description,
  };
}

@end
