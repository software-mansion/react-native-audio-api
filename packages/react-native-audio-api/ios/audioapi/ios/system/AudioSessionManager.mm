#import <AVFAudio/AVFAudio.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/AudioSessionOptions.h>
#define LOG_MODULE AudioSessionManager
#import <audioapi/ios/utils/Log.h>

#include <audioapi/core/utils/Constants.h>

@interface AudioSessionManager ()

- (NSString *)formatPorts:(NSArray<AVAudioSessionPortDescription *> *)ports;

@end

@implementation AudioSessionManager

static AudioSessionManager *_sharedInstance = nil;
static dispatch_once_t _sharedInstanceOnce;

- (instancetype)init
{
  if (self = [super init]) {
    self.audioSession = [AVAudioSession sharedInstance];
    [self applyDefaults];
  }

  return self;
}

+ (instancetype)sharedInstance
{
  dispatch_once(&_sharedInstanceOnce, ^{
    if (_sharedInstance == nil) {
      _sharedInstance = [[AudioSessionManager alloc] init];
    }
  });
  return _sharedInstance;
}

+ (void)setSharedInstanceForTesting:(AudioSessionManager *)instance
{
  // Spends the token, so a later `sharedInstance` never replaces `instance`.
  dispatch_once(&_sharedInstanceOnce, ^{});
  _sharedInstance = instance;
}

- (void)applyDefaults
{
  self.isActive = false;
  self.shouldManageSession = true;

  self.desiredCategory = AVAudioSessionCategoryPlayback;
  self.desiredMode = AVAudioSessionModeDefault;
  self.desiredOptions = 0;
  self.allowHapticsAndSounds = false;
  self.notifyOthersOnDeactivation = true;
}

- (void)cleanup
{
  [self setActive:false error:nil];
  [self setInputDevice:nil error:nil];
  [self resetPreferredIOBufferFrames];
  [self applyDefaults];
}

- (bool)areDesiredOptionsSet
{
  return (
      self.audioSession.category == self.desiredCategory &&
      self.audioSession.mode == self.desiredMode &&
      self.audioSession.categoryOptions == self.desiredOptions &&
      self.audioSession.allowHapticsAndSystemSoundsDuringRecording == self.allowHapticsAndSounds);
}

- (void)setPreferredIOBufferFrames:(int)frames
{
  if (!self.shouldManageSession || self.audioSession == nil) {
    return;
  }

  double duration = frames / self.audioSession.sampleRate;

  NSError *error = nil;
  if (![self.audioSession setPreferredIOBufferDuration:duration error:&error]) {
    AUDIO_LOG_ERROR(
        "Error while requesting IO buffer duration %f s: %{public}@",
        duration,
        [error debugDescription]);
  }
}

- (void)resetPreferredIOBufferFrames
{
  [self setPreferredIOBufferFrames:audioapi::RENDER_QUANTUM_SIZE];
}

- (bool)configureAudioSession:(NSError **)outError
{
  if (!self.shouldManageSession || [self areDesiredOptionsSet]) {
    return true;
  }

  NSError *categoryError = nil;
  [self.audioSession setCategory:self.desiredCategory
                            mode:self.desiredMode
                         options:self.desiredOptions
                           error:&categoryError];

  if (categoryError != nil) {
    AUDIO_LOG_ERROR(
        "Error while configuring audio session: %{public}@", [categoryError debugDescription]);
    if (outError != nil) {
      *outError = categoryError;
    }
    return false;
  }
  AUDIO_LOG_DEBUG(
      "Configured audio session: category=%{public}@, mode=%{public}@, options=%lu",
      self.audioSession.category,
      self.audioSession.mode,
      (unsigned long)self.audioSession.categoryOptions);

  if (@available(iOS 13.0, *)) {
    if (self.audioSession.allowHapticsAndSystemSoundsDuringRecording !=
        self.allowHapticsAndSounds) {
      NSError *hapticsError = nil;
      [self.audioSession setAllowHapticsAndSystemSoundsDuringRecording:self.allowHapticsAndSounds
                                                                 error:&hapticsError];

      if (hapticsError != nil) {
        AUDIO_LOG_ERROR(
            "Error while setting allowHapticsAndSystemSoundsDuringRecording: %{public}@",
            [hapticsError debugDescription]);
        if (outError != nil) {
          *outError = hapticsError;
        }
        return false;
      }
    }
  }

  return true;
}

- (void)setSessionOptions:(const audioapi::IOSSessionOptions &)sessionOptions
{
  AVAudioSessionCategory category = audioapi::categoryFrom(sessionOptions.category);
  AVAudioSessionMode mode = audioapi::modeFrom(sessionOptions.mode);
  AVAudioSessionCategoryOptions options = audioapi::categoryOptionsFrom(sessionOptions.options);
  BOOL allowHaptics = sessionOptions.allowHaptics;
  bool configChanged = false;

  if (category != self.desiredCategory || mode != self.desiredMode ||
      options != self.desiredOptions || allowHaptics != self.allowHapticsAndSounds) {
    configChanged = true;
  }

  if (configChanged) {
    AudioEngine *audioEngine = [AudioEngine sharedInstance];
    [audioEngine markSessionDeactivationInvalidatedGraph];
  }

  self.desiredCategory = category;
  self.desiredMode = mode;
  self.desiredOptions = options;
  self.allowHapticsAndSounds = allowHaptics;
  self.notifyOthersOnDeactivation = sessionOptions.notifyOthersOnDeactivation;

  if (configChanged && self.isActive) {
    [self configureAudioSession:nil];
  }
}

- (bool)setActive:(bool)active error:(NSError **)error
{
  if (active) {
    return [self ensureActive:false error:error];
  }

  if (!self.shouldManageSession) {
    return true;
  }

  if (!self.isActive) {
    return true;
  }

  AVAudioSessionSetActiveOptions options = active
      ? 0
      : (self.notifyOthersOnDeactivation ? AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
                                         : 0);
  bool success = [self.audioSession setActive:active withOptions:options error:error];

  if (success) {
    self.isActive = active;
  }

  return success;
}

- (bool)ensureActive:(bool)force error:(NSError **)error
{
  return [self activateSessionIfNeeded:force error:error];
}

- (bool)activateSessionIfNeeded:(bool)force error:(NSError **)error
{
  if (!self.shouldManageSession) {
    return true;
  }

  if (self.isActive && !force) {
    return true;
  }

  if (![self configureAudioSession:error]) {
    return false;
  }

  bool success = [self.audioSession setActive:true withOptions:0 error:error];

  if (success) {
    self.isActive = true;
  }

  return success;
}

- (void)markInactive
{
  // AVAudioSession does not expose a reliable active-state query, so drop our cached flag and
  // force the next audio operation to re-assert activation.
  self.isActive = false;
}

- (void)disableSessionManagement
{
  self.shouldManageSession = false;
}

- (NSNumber *)getDevicePreferredSampleRate
{
  return [NSNumber numberWithFloat:[self.audioSession sampleRate]];
}

- (NSNumber *)getSystemVolume
{
  return [NSNumber numberWithFloat:[self.audioSession outputVolume]];
}

- (NSString *)inputDiagnosticsSnapshot
{
  AVAudioSessionRouteDescription *route = [self.audioSession currentRoute];
  NSArray<AVAudioSessionPortDescription *> *inputs = route != nil ? route.inputs : @[];
  NSArray<AVAudioSessionPortDescription *> *outputs = route != nil ? route.outputs : @[];

  return [NSString stringWithFormat:
                       @"session={active=%@, shouldManage=%@, category=%@, mode=%@, options=%lu, "
                       @"sampleRate=%f, inputChannels=%lu}; route={inputs=%@, outputs=%@}",
                       self.isActive ? @"true" : @"false",
                       self.shouldManageSession ? @"true" : @"false",
                       self.audioSession.category ?: @"(null)",
                       self.audioSession.mode ?: @"(null)",
                       (unsigned long)self.audioSession.categoryOptions,
                       self.audioSession.sampleRate,
                       (unsigned long)self.audioSession.inputNumberOfChannels,
                       [self formatPorts:inputs],
                       [self formatPorts:outputs]];
}

- (NSString *)formatPorts:(NSArray<AVAudioSessionPortDescription *> *)ports
{
  if (ports.count == 0) {
    return @"[]";
  }

  NSMutableArray<NSString *> *formattedPorts =
      [[NSMutableArray alloc] initWithCapacity:ports.count];

  for (AVAudioSessionPortDescription *port in ports) {
    [formattedPorts addObject:[NSString stringWithFormat:@"%@(%@,%@)",
                                                         port.portName ?: @"unknown",
                                                         port.portType ?: @"unknown",
                                                         port.UID ?: @"unknown"]];
  }

  return [NSString stringWithFormat:@"[%@]", [formattedPorts componentsJoinedByString:@", "]];
}
- (NSDictionary<NSString *, NSArray<NSDictionary *> *> *)devicesInfo
{
  AVAudioSessionRouteDescription *currentRoute = [self.audioSession currentRoute];
  NSArray<NSDictionary *> *currentOutputs = [self parseDeviceList:currentRoute.outputs];

  return @{
    @"availableInputs" : [self parseDeviceList:[self.audioSession availableInputs]],
    @"currentInputs" : [self parseDeviceList:currentRoute.inputs],
    @"availableOutputs" : currentOutputs,
    @"currentOutputs" : currentOutputs,
  };
}

- (NSArray<NSDictionary *> *)parseDeviceList:(NSArray<AVAudioSessionPortDescription *> *)devices
{
  NSMutableArray<NSDictionary *> *deviceList = [[NSMutableArray alloc] init];

  for (AVAudioSessionPortDescription *device in devices) {
    [deviceList addObject:@{
      @"name" : device.portName,
      @"category" : device.portType,
      @"id" : device.UID,
    }];
  }

  return deviceList;
}

- (BOOL)setInputDevice:(NSString *)deviceId error:(NSError **)error
{
  NSError *systemError = nil;

  if (deviceId == nil) {
    if (![self.audioSession setPreferredInput:nil error:&systemError]) {
      [AudioAPIError fail:error with:[AudioAPIError preferredInputRejected:systemError]];
      return NO;
    }
    return YES;
  }

  AVAudioSessionPortDescription *selectedInput = nil;
  for (AVAudioSessionPortDescription *input in [self.audioSession availableInputs]) {
    if ([input.UID isEqualToString:deviceId]) {
      selectedInput = input;
      break;
    }
  }

  if (selectedInput == nil) {
    [AudioAPIError fail:error with:[AudioAPIError inputDeviceNotFound:deviceId]];
    return NO;
  }

  if (![self.audioSession setPreferredInput:selectedInput error:&systemError]) {
    [AudioAPIError fail:error with:[AudioAPIError preferredInputRejected:systemError]];
    return NO;
  }

  return YES;
}

- (double)outputLatencySeconds
{
  return self.audioSession.outputLatency;
}

- (double)inputLatencySeconds
{
  return self.audioSession.inputLatency;
}

- (double)ioBufferDurationSeconds
{
  return self.audioSession.IOBufferDuration;
}

@end
