#import <UIKit/UIKit.h>

#import <audioapi/events/AudioEvent.h>
#import <audioapi/events/EventDispatcher.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioEngineToken.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/SystemNotificationManager.h>
#define LOG_MODULE SystemNotificationManager
#import <audioapi/ios/utils/Dispatch.h>
#import <audioapi/ios/utils/Log.h>

@implementation SystemNotificationManager {
  std::shared_ptr<audioapi::EventDispatcher> _eventDispatcher;
  /// Main queue.
  BOOL _isCleanedUp;
}

static NSString *NotificationManagerContext = @"SystemNotificationManagerContext";

- (instancetype)initWithEventDispatcher:(std::shared_ptr<audioapi::EventDispatcher>)eventDispatcher
{
  if (self = [super init]) {
    _eventDispatcher = std::move(eventDispatcher);
    self.notificationCenter = [NSNotificationCenter defaultCenter];
    self.audioInterruptionsObserved = false;
    self.recordingInterruptionsObserved = false;

    [self configureNotifications];
  }

  return self;
}

- (void)cleanup
{
  [self observeVolumeChanges:NO];
  [self.notificationCenter removeObserver:self];

  // The timer is scheduled on the main run loop and must be invalidated there; it also retains
  // this manager until then.
  RunOnMainQueueSync(^{
    self->_isCleanedUp = YES;
    [self stopPollingSecondaryAudioHint];
  });
}

/// Queues @p work on the main queue, dropped if `cleanup` runs first: the engine and the session
/// it would change are shared with the next install.
- (void)runOnMainQueue:(dispatch_block_t)work
{
  dispatch_async(dispatch_get_main_queue(), ^{
    if (!self->_isCleanedUp) {
      work();
    }
  });
}

- (void)observeAudioInterruptions:(BOOL)enabled
{
  self.audioInterruptionsObserved = enabled;
}

- (void)observeRecordingInterruptions:(BOOL)enabled
{
  // On the main queue, where interruptions are handled, so one starting meanwhile is reported once.
  [self runOnMainQueue:^{
    bool turnedOn = enabled && !self.recordingInterruptionsObserved;
    self.recordingInterruptionsObserved = enabled;
    if (turnedOn && [[AudioEngine sharedInstance] isInputInterrupted]) {
      [self emitInterruption:"began" shouldResume:false source:"recording"];
    }
  }];
}

- (bool)isRecordingInterruptionObserved
{
  return self.recordingInterruptionsObserved && [[AudioEngine sharedInstance] isInputActive];
}

- (bool)isInterruptionObserved
{
  return self.audioInterruptionsObserved || [self isRecordingInterruptionObserved];
}

- (void)activelyReclaimSession:(BOOL)enabled
{
  if (!enabled) {
    [self stopPollingSecondaryAudioHint];

    [self.notificationCenter removeObserver:self
                                       name:AVAudioSessionSilenceSecondaryAudioHintNotification
                                     object:nil];
    return;
  }

  [self.notificationCenter addObserver:self
                              selector:@selector(handleSecondaryAudio:)
                                  name:AVAudioSessionSilenceSecondaryAudioHintNotification
                                object:nil];

  [self runOnMainQueue:^{ [self startPollingSecondaryAudioHint]; }];
}

// WARNING: this does not work in a simulator environment, test it on a real
// device
- (void)observeVolumeChanges:(BOOL)enabled
{
  if (self.volumeChangesObserved == enabled) {
    return;
  }

  if (enabled) {
    [[AVAudioSession sharedInstance] addObserver:self
                                      forKeyPath:@"outputVolume"
                                         options:NSKeyValueObservingOptionNew
                                         context:(void *)&NotificationManagerContext];
  } else {
    [[AVAudioSession sharedInstance] removeObserver:self
                                         forKeyPath:@"outputVolume"
                                            context:(void *)&NotificationManagerContext];
  }

  self.volumeChangesObserved = enabled;
}

- (void)configureNotifications
{
  [self.notificationCenter addObserver:self
                              selector:@selector(handleRouteChange:)
                                  name:AVAudioSessionRouteChangeNotification
                                object:nil];
  [self.notificationCenter addObserver:self
                              selector:@selector(handleMediaServicesReset:)
                                  name:AVAudioSessionMediaServicesWereResetNotification
                                object:nil];
  [self.notificationCenter addObserver:self
                              selector:@selector(handleEngineConfigurationChange:)
                                  name:AVAudioEngineConfigurationChangeNotification
                                object:nil];
  [self.notificationCenter addObserver:self
                              selector:@selector(handleInterruption:)
                                  name:AVAudioSessionInterruptionNotification
                                object:nil];
  [self.notificationCenter addObserver:self
                              selector:@selector(handleWillEnterForeground:)
                                  name:UIApplicationWillEnterForegroundNotification
                                object:nil];
  [self.notificationCenter addObserver:self
                              selector:@selector(handleDidBecomeActive:)
                                  name:UIApplicationDidBecomeActiveNotification
                                object:nil];
}

- (void)observeValueForKeyPath:(NSString *)keyPath
                      ofObject:(id)object
                        change:(NSDictionary *)change
                       context:(void *)context
{
  if (context != &NotificationManagerContext) {
    return;
  }

  if ([keyPath isEqualToString:@"outputVolume"]) {
    if (self.volumeChangesObserved) {
      _eventDispatcher->broadcastEvent(
          audioapi::AudioEvent::VOLUME_CHANGE,
          audioapi::DoubleValuePayload{.value = [change[@"new"] floatValue]});
    }
  }
}

- (void)handleWillEnterForeground:(NSNotification *)notification
{
  AUDIO_LOG_TRACE_FUNCTION();
  [self retryInterruptedRecordingIfNeeded];
}

- (void)handleDidBecomeActive:(NSNotification *)notification
{
  AUDIO_LOG_TRACE_FUNCTION();
  [self retryInterruptedRecordingIfNeeded];
}

- (void)emitInterruption:(std::string)type
            shouldResume:(bool)shouldResume
                  source:(std::string)source
{
  _eventDispatcher->broadcastEvent(
      audioapi::AudioEvent::INTERRUPTION,
      audioapi::InterruptionPayload{.type = type, .shouldResume = shouldResume, .source = source});
}

/// Each observer reports the session interruption as its own event, as on Android, where they are
/// separate system signals.
- (void)emitInterruptionBegan
{
  if (self.audioInterruptionsObserved) {
    [self emitInterruption:"began" shouldResume:false source:"audio"];
  }
  if ([self isRecordingInterruptionObserved]) {
    [self emitInterruption:"began" shouldResume:false source:"recording"];
  }
}

- (void)emitInterruptionEnded:(bool)shouldResume outcome:(AudioEngineInterruptionEndOutcome)outcome
{
  if (self.audioInterruptionsObserved) {
    [self emitInterruption:"ended" shouldResume:shouldResume source:"audio"];
  }
  // Not for a recorder the app paused or stopped meanwhile: it does not get the microphone back.
  // Apple's hint is about playback, so the recording resumes on its own, unless playback shares
  // the engine and the hint left it paused.
  if ([self isRecordingInterruptionObserved]) {
    const bool recordingResumes = outcome != AudioEngineInterruptionEndOutcomePaused;
    [self emitInterruption:"ended" shouldResume:recordingResumes source:"recording"];
  }
}

- (void)handleInterruptionBegin
{
  AudioEngine *audioEngine = [AudioEngine sharedInstance];
  AudioSessionManager *sessionManager = [AudioSessionManager sharedInstance];

  [self runOnMainQueue:^{
    AUDIO_LOG_TRACE("handleInterruptionBegin");
    self.interruptionEndedDelivered = false;
    bool transitioned = [audioEngine onInterruptionBegin];
    [sessionManager markInactive];
    if (transitioned) {
      self.interruptionShouldResume = nil;
      [self emitInterruptionBegan];
    }
    AUDIO_LOG_DEBUG(
        "handleInterruptionBegin transitioned=%{public}s emittedToJs=%{public}s engineState=%{public}s sessionActive=%{public}s",
        logBool(transitioned),
        logBool(transitioned && [self isInterruptionObserved]),
        audioEngineStateName([audioEngine getState]),
        logBool(sessionManager.isActive));
  }];
}

- (void)handleInterruptionEnd:(bool)shouldResume
{
  AudioEngine *audioEngine = [AudioEngine sharedInstance];

  [self runOnMainQueue:^{
    AUDIO_LOG_TRACE("handleInterruptionEnd shouldResume=%{public}s", logBool(shouldResume));
    self.interruptionEndedDelivered = true;
    AudioEngineInterruptionEndOutcome outcome = [audioEngine onInterruptionEnd:shouldResume];
    bool emitted = outcome == AudioEngineInterruptionEndOutcomeRunning ||
        outcome == AudioEngineInterruptionEndOutcomePaused;
    if (emitted) {
      [self emitInterruptionEnded:shouldResume outcome:outcome];
    }
    AUDIO_LOG_DEBUG(
        "handleInterruptionEnd outcome=%{public}s emittedToJs=%{public}s engineState=%{public}s",
        audioEngineInterruptionEndOutcomeName(outcome),
        logBool(emitted && [self isInterruptionObserved]),
        audioEngineStateName([audioEngine getState]));
  }];
}

- (bool)shouldResumeForInterruptionRecovery
{
  if (self.interruptionShouldResume == nil) {
    return true;
  }

  return self.interruptionShouldResume.boolValue;
}

- (void)retryInterruptedRecordingIfNeeded
{
  AUDIO_LOG_TRACE_FUNCTION();
  AudioEngine *audioEngine = [AudioEngine sharedInstance];
  AudioEngineState engineState = [audioEngine getState];
  bool retry = self.interruptionEndedDelivered && engineState == AudioEngineStateInterrupted;

  if (!retry) {
    AUDIO_LOG_TRACE(
        "retryInterruptedRecordingIfNeeded skipping interruptionEndedDelivered=%{public}s engineState=%{public}s",
        logBool(self.interruptionEndedDelivered),
        audioEngineStateName(engineState));
    return;
  }

  bool shouldResume = [self shouldResumeForInterruptionRecovery];
  AUDIO_LOG_DEBUG(
      "retryInterruptedRecordingIfNeeded retrying shouldResume=%{public}s interruptionShouldResume=%{public}s engineState=%{public}s",
      logBool(shouldResume),
      self.interruptionShouldResume == nil ? "nil"
                                           : logBool(self.interruptionShouldResume.boolValue),
      audioEngineStateName(engineState));
  [self handleInterruptionEnd:shouldResume];
}

- (void)handleInterruption:(NSNotification *)notification
{
  NSInteger interruptionType =
      [notification.userInfo[AVAudioSessionInterruptionTypeKey] integerValue];
  NSInteger interruptionOption =
      [notification.userInfo[AVAudioSessionInterruptionOptionKey] integerValue];

  if (interruptionType == AVAudioSessionInterruptionTypeBegan) {
    AUDIO_LOG_TRACE("AVAudioSession interruption began");
    [self handleInterruptionBegin];
    return;
  }

  bool shouldResume = interruptionOption == AVAudioSessionInterruptionOptionShouldResume;
  AUDIO_LOG_TRACE(
      "AVAudioSession interruption ended shouldResume=%{public}s", logBool(shouldResume));
  AUDIO_LOG_DEBUG("AVAudioSession interruption ended option=%ld", (long)interruptionOption);

  [self runOnMainQueue:^{ self.interruptionShouldResume = @(shouldResume); }];
  [self handleInterruptionEnd:shouldResume];
}

- (void)handleSecondaryAudio:(NSNotification *)notification
{
  NSInteger secondaryAudioType =
      [notification.userInfo[AVAudioSessionSilenceSecondaryAudioHintTypeKey] integerValue];

  if (secondaryAudioType == AVAudioSessionSilenceSecondaryAudioHintTypeBegin) {
    AUDIO_LOG_TRACE("secondary audio hint began");
    [self handleInterruptionBegin];
    return;
  }

  bool shouldResume = secondaryAudioType == AVAudioSessionSilenceSecondaryAudioHintTypeEnd;
  AUDIO_LOG_TRACE("secondary audio hint ended shouldResume=%{public}s", logBool(shouldResume));

  [self handleInterruptionEnd:shouldResume];
}

- (void)handleRouteChange:(NSNotification *)notification
{
  NSInteger routeChangeReason =
      [notification.userInfo[AVAudioSessionRouteChangeReasonKey] integerValue];
  NSString *reasonStr;

  switch (routeChangeReason) {
    case AVAudioSessionRouteChangeReasonUnknown:
      reasonStr = @"Unknown";
      break;
    case AVAudioSessionRouteChangeReasonOverride:
      reasonStr = @"Override";
      break;
    case AVAudioSessionRouteChangeReasonCategoryChange:
      reasonStr = @"CategoryChange";
      break;
    case AVAudioSessionRouteChangeReasonWakeFromSleep:
      reasonStr = @"WakeFromSleep";
      break;
    case AVAudioSessionRouteChangeReasonNewDeviceAvailable:
      reasonStr = @"NewDeviceAvailable";
      break;
    case AVAudioSessionRouteChangeReasonOldDeviceUnavailable:
      reasonStr = @"OldDeviceUnavailable";
      break;
    case AVAudioSessionRouteChangeReasonRouteConfigurationChange:
      reasonStr = @"ConfigurationChange";
      break;
    case AVAudioSessionRouteChangeReasonNoSuitableRouteForCategory:
      reasonStr = @"NoSuitableRouteForCategory";
      break;
    default:
      reasonStr = @"Unknown";
      break;
  }

  _eventDispatcher->broadcastEvent(
      audioapi::AudioEvent::ROUTE_CHANGE,
      audioapi::StringPayload{.name = "reason", .reason = [reasonStr UTF8String]});

  switch (routeChangeReason) {
    case AVAudioSessionRouteChangeReasonNewDeviceAvailable:
    case AVAudioSessionRouteChangeReasonOldDeviceUnavailable:
    case AVAudioSessionRouteChangeReasonRouteConfigurationChange: {
      // Not a restart: a rebuild posts RouteConfigurationChange itself, so restarting would loop.
      // Real format changes arrive as AVAudioEngineConfigurationChangeNotification.
      AudioEngine *audioEngine = [AudioEngine sharedInstance];
      [self runOnMainQueue:^{ [audioEngine onRouteChange]; }];
      break;
    }
    default:
      break;
  }
}

- (void)handleMediaServicesReset:(NSNotification *)notification
{
  AudioEngine *audioEngine = [AudioEngine sharedInstance];
  AudioSessionManager *sessionManager = [AudioSessionManager sharedInstance];

  if (![audioEngine isInUse] && !sessionManager.isActive) {
    return;
  }

  AUDIO_LOG_WARNING("Media services have been reset, tearing down and rebuilding everything.");

  [self runOnMainQueue:^{
    bool wasSessionActive = sessionManager.isActive;
    [sessionManager markInactive];

    if (wasSessionActive) {
      [sessionManager ensureActive:true error:nil];
    }

    [audioEngine restartAudioEngine];
  }];
}

- (void)handleEngineConfigurationChange:(NSNotification *)notification
{
  AudioEngine *audioEngine = [AudioEngine sharedInstance];
  AudioSessionManager *sessionManager = [AudioSessionManager sharedInstance];

  // A token, not the engine: AVFAudio can post this from its own queue while the engine is
  // being deallocated on another thread, and a weak reference to it would abort the process.
  AudioEngineToken *engineToken = [AudioEngineToken tokenForEngine:notification.object];

  [self runOnMainQueue:^{
    AUDIO_LOG_TRACE("engine configuration change");
    // object:nil also delivers other libraries' engines and ones we already replaced;
    // only a change on our current engine needs a restart.
    if (![audioEngine isCurrentEngineToken:engineToken]) {
      AUDIO_LOG_DEBUG("engine configuration change ignored: not the current engine");
      return;
    }

    AudioEngineState engineState = [audioEngine getState];
    // A configuration change is an I/O-unit stop, not a resume trigger. Restarting
    // while Interrupted races with onInterruptionEnd and the foreground retry: it
    // marks the session inactive and rebuilds a graph that cannot start. Leave
    // recovery on those paths; remember the format may have changed so they still
    // rebuild.
    if (engineState == AudioEngineStateInterrupted) {
      AUDIO_LOG_DEBUG(
          "engine configuration change while interrupted: marking graph for rebuild engineState=%{public}s",
          audioEngineStateName(engineState));
      [audioEngine markGraphNeedsRebuild];
      return;
    }
    AUDIO_LOG_DEBUG(
        "engine configuration change restarting engineState=%{public}s sessionActive=%{public}s",
        audioEngineStateName(engineState),
        logBool(sessionManager.isActive));
    [sessionManager markInactive];
    [audioEngine restartAudioEngine];
  }];
}

- (void)startPollingSecondaryAudioHint
{
  if (self.hintPollingTimer) {
    [self.hintPollingTimer invalidate];
    self.hintPollingTimer = nil;
  }

  self.wasOtherAudioPlaying = false;
  self.hintPollingTimer = [NSTimer scheduledTimerWithTimeInterval:0.5
                                                           target:self
                                                         selector:@selector(checkSecondaryAudioHint)
                                                         userInfo:nil
                                                          repeats:true];

  [[NSRunLoop mainRunLoop] addTimer:self.hintPollingTimer forMode:NSRunLoopCommonModes];
}

- (void)stopPollingSecondaryAudioHint
{
  [self.hintPollingTimer invalidate];
  self.hintPollingTimer = nil;
}

- (void)checkSecondaryAudioHint
{
  BOOL shouldSilence = [AVAudioSession sharedInstance].secondaryAudioShouldBeSilencedHint;

  if (shouldSilence == self.wasOtherAudioPlaying) {
    return;
  }

  self.wasOtherAudioPlaying = shouldSilence;

  AUDIO_LOG_TRACE("secondaryAudioShouldBeSilencedHint=%{public}s", logBool(shouldSilence));

  if (shouldSilence) {
    [self handleInterruptionBegin];
    return;
  }

  [self handleInterruptionEnd:[self shouldResumeForInterruptionRecovery]];
}

@end
