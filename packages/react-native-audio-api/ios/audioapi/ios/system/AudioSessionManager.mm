#import <AVFAudio/AVFAudio.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager+Testing.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#define LOG_MODULE AudioSessionManager
#import <audioapi/ios/utils/Log.h>

#include <audioapi/core/utils/Constants.h>

@interface AudioSessionManager ()

- (void)restoreDefaults;
- (NSString *)formatPorts:(NSArray<AVAudioSessionPortDescription *> *)ports;

@end

// Bit positions from AVAudioSessionTypes.h. Using masks instead of enum case names avoids build breaks when
// earlier sdks shipped with Xcode do not see certain options
// todo: remove when most common eas xcode images will be shipped with needed xcode versions
// https://docs.expo.dev/build-reference/infrastructure/#ios-server-images
static const AVAudioSessionCategoryOptions
    RNAudioSessionCategoryOptionBluetoothHighQualityRecordingMask = 1 << 19;
static const AVAudioSessionCategoryOptions RNAudioSessionCategoryOptionFarFieldInputMask = 1 << 18;

@implementation AudioSessionManager

static AudioSessionManager *_sharedInstance = nil;
static dispatch_once_t _sharedInstanceOnce;

- (instancetype)init
{
  if (self = [super init]) {
    self.audioSession = [AVAudioSession sharedInstance];
    self.isActive = false;
    [self restoreDefaults];
  }

  return self;
}

+ (instancetype)sharedInstance
{
  dispatch_once(&_sharedInstanceOnce, ^{ _sharedInstance = [[AudioSessionManager alloc] init]; });
  return _sharedInstance;
}

- (instancetype)initForTesting
{
  return [self init];
}

+ (void)setSharedInstanceForTesting:(AudioSessionManager *)instance
{
  // Spends the token, so a later `sharedInstance` never replaces `instance`.
  dispatch_once(&_sharedInstanceOnce, ^{});
  _sharedInstance = instance;
}

- (void)cleanup
{
  // The preference outlives the JS runtime.
  [self resetPreferredIOBufferFrames];

  // `isActive` dates from before the host took the session over. Kept, it would let the next
  // teardown deactivate the host's session.
  if (!self.shouldManageSession) {
    [self markInactive];
  }

  [self restoreDefaults];
}

// Leaves `isActive`, which follows the session itself.
- (void)restoreDefaults
{
  self.shouldManageSession = true;

  self.desiredCategory = AVAudioSessionCategoryPlayback;
  self.desiredMode = AVAudioSessionModeDefault;
  self.desiredOptions = 0;
  self.allowHapticsAndSounds = false;
  self.notifyOthersOnDeactivation = true;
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

- (void)setAudioSessionOptions:(NSString *)categoryStr
                          mode:(NSString *)modeStr
                       options:(NSArray *)optionsArray
                  allowHaptics:(BOOL)allowHaptics
    notifyOthersOnDeactivation:(BOOL)notifyOthersOnDeactivation
{
  AVAudioSessionCategory category = [self categoryFromString:categoryStr];
  AVAudioSessionMode mode = [self modeFromString:modeStr];
  AVAudioSessionCategoryOptions options = [self optionsFromArray:optionsArray];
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
  self.notifyOthersOnDeactivation = notifyOthersOnDeactivation;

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
  NSError *failure = nil;
  bool success = [self.audioSession setActive:active withOptions:options error:&failure];

  // Before iOS 26, deactivating with audio still running fails as busy, yet the session ends up
  // inactive.
  if (success || failure.code == AVAudioSessionErrorCodeIsBusy) {
    self.isActive = active;
  }

  if (error != nil) {
    *error = failure;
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
  NSArray<NSDictionary *> *currentOutputs =
      [self parseDeviceList:[[self.audioSession currentRoute] outputs]];

  // iOS lists no outputs beyond the current route.
  return @{
    @"availableInputs" : [self parseDeviceList:[self.audioSession availableInputs]],
    @"currentInputs" : [self parseDeviceList:[[self.audioSession currentRoute] inputs]],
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
  AVAudioSessionPortDescription *selectedInput = nil;

  if (deviceId != nil) {
    for (AVAudioSessionPortDescription *input in [self.audioSession availableInputs]) {
      if ([input.UID isEqualToString:deviceId]) {
        selectedInput = input;
        break;
      }
    }

    if (selectedInput == nil) {
      [AudioAPIError fail:error
                     with:[AudioAPIError errorWithCode:AudioAPIErrorCodeInputDeviceNotFound
                                                detail:deviceId]];
      return NO;
    }
  }

  NSError *systemError = nil;
  [self.audioSession setPreferredInput:selectedInput error:&systemError];

  if (systemError != nil) {
    [AudioAPIError fail:error
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodePreferredInputRejected
                                         systemError:systemError]];
    return NO;
  }

  return YES;
}

- (AVAudioSessionCategory)categoryFromString:(NSString *)categorySTR
{
  AVAudioSessionCategory category = 0;

  if ([categorySTR isEqualToString:@"ambient"]) {
    category = AVAudioSessionCategoryAmbient;
  } else if ([categorySTR isEqualToString:@"multiRoute"]) {
    category = AVAudioSessionCategoryMultiRoute;
  } else if ([categorySTR isEqualToString:@"playAndRecord"]) {
    category = AVAudioSessionCategoryPlayAndRecord;
  } else if ([categorySTR isEqualToString:@"playback"]) {
    category = AVAudioSessionCategoryPlayback;
  } else if ([categorySTR isEqualToString:@"record"]) {
    category = AVAudioSessionCategoryRecord;
  } else if ([categorySTR isEqualToString:@"soloAmbient"]) {
    category = AVAudioSessionCategorySoloAmbient;
  }

  return category;
}

- (AVAudioSessionMode)modeFromString:(NSString *)modeSTR
{
  AVAudioSessionMode mode = 0;

  if ([modeSTR isEqualToString:@"default"]) {
    mode = AVAudioSessionModeDefault;
  } else if ([modeSTR isEqualToString:@"dualRoute"]) {
    if (@available(iOS 26.2, *)) {
      // under the hood, its only string, refer to lines at the top of the file for more info
      mode = (AVAudioSessionMode) @"AVAudioSessionModeDualRoute";
    } else {
      mode = AVAudioSessionModeDefault;
    }
  } else if ([modeSTR isEqualToString:@"gameChat"]) {
    mode = AVAudioSessionModeGameChat;
  } else if ([modeSTR isEqualToString:@"measurement"]) {
    mode = AVAudioSessionModeMeasurement;
  } else if ([modeSTR isEqualToString:@"moviePlayback"]) {
    mode = AVAudioSessionModeMoviePlayback;
  } else if ([modeSTR isEqualToString:@"shortFormVideo"]) {
    if (@available(iOS 26.0, *)) {
      // under the hood, its only string, refer to lines at the top of the file for more info
      mode = (AVAudioSessionMode) @"AVAudioSessionModeShortFormVideo";
    } else {
      mode = AVAudioSessionModeDefault;
    }
  } else if ([modeSTR isEqualToString:@"spokenAudio"]) {
    mode = AVAudioSessionModeSpokenAudio;
  } else if ([modeSTR isEqualToString:@"videoChat"]) {
    mode = AVAudioSessionModeVideoChat;
  } else if ([modeSTR isEqualToString:@"videoRecording"]) {
    mode = AVAudioSessionModeVideoRecording;
  } else if ([modeSTR isEqualToString:@"voiceChat"]) {
    mode = AVAudioSessionModeVoiceChat;
  } else if ([modeSTR isEqualToString:@"voicePrompt"]) {
    mode = AVAudioSessionModeVoicePrompt;
  }

  return mode;
}

- (AVAudioSessionCategoryOptions)optionsFromArray:(NSArray *)optionsArray
{
  AVAudioSessionCategoryOptions options = 0;

  for (NSString *option in optionsArray) {
    if ([option isEqualToString:@"allowAirPlay"]) {
      options |= AVAudioSessionCategoryOptionAllowAirPlay;
      continue;
    }

    if ([option isEqualToString:@"allowBluetoothA2DP"]) {
      options |= AVAudioSessionCategoryOptionAllowBluetoothA2DP;
      continue;
    }

    if ([option isEqualToString:@"allowBluetoothHFP"]) {
      options |= AVAudioSessionCategoryOptionAllowBluetoothHFP;
      continue;
    }

    if ([option isEqualToString:@"bluetoothHighQualityRecording"]) {
      if (@available(iOS 26.0, *)) {
        // not available in the european union
        options |= RNAudioSessionCategoryOptionBluetoothHighQualityRecordingMask;
      }
      continue;
    }

    if ([option isEqualToString:@"defaultToSpeaker"]) {
      options |= AVAudioSessionCategoryOptionDefaultToSpeaker;
      continue;
    }

    if ([option isEqualToString:@"duckOthers"]) {
      options |= AVAudioSessionCategoryOptionDuckOthers;
      continue;
    }

    if ([option isEqualToString:@"farFieldInput"]) {
      if (@available(iOS 26.2, *)) {
        options |= RNAudioSessionCategoryOptionFarFieldInputMask;
      }
      continue;
    }

    if ([option isEqualToString:@"interruptSpokenAudioAndMixWithOthers"]) {
      options |= AVAudioSessionCategoryOptionInterruptSpokenAudioAndMixWithOthers;
      continue;
    }

    if ([option isEqualToString:@"mixWithOthers"]) {
      options |= AVAudioSessionCategoryOptionMixWithOthers;
      continue;
    }

    if ([option isEqualToString:@"overrideMutedMicrophoneInterruption"]) {
      options |= AVAudioSessionCategoryOptionOverrideMutedMicrophoneInterruption;
      continue;
    }
  }

  return options;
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
