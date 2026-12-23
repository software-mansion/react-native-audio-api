#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine+Testing.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioEngineToken.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#define LOG_MODULE AudioEngine
#import <audioapi/ios/utils/Log.h>

#include <audioapi/core/inputs/ActiveRecorderHandle.h>
#include <mutex>

@interface AudioEngineSourceRegistration : NSObject

@property (nonatomic, copy) AVAudioSourceNodeRenderBlock renderBlock;
@property (nonatomic, assign) float sampleRate;
@property (nonatomic, assign) AVAudioChannelCount channelCount;
@property (nonatomic, copy) OnOutputRecoveryFailedBlock onOutputRecoveryFailed;

@end

@implementation AudioEngineSourceRegistration
@end

@interface AudioEngineInputRegistration : NSObject

@property (nonatomic, copy) AVAudioSinkNodeReceiverBlock receiverBlock;
@property (nonatomic, assign) BOOL voiceProcessingEnabled;
@property (nonatomic, copy) AudioEngineInputNotificationBlock onInputNotification;
@property (nonatomic, assign) BOOL suspended;

@end

@implementation AudioEngineInputRegistration
@end

@interface AudioEngine () {
  /// Guards the engine and its tracked graph. Never taken on a thread AVFoundation owns:
  /// dealloc, stop, reset, prepare and start can wait on the calling thread.
  std::mutex _engineLock;
  /// Tracks whether voice processing is currently engaged on the system input
  /// node of the live engine instance. Reset whenever the engine is recreated.
  BOOL _voiceProcessingApplied;
}

@property (nonatomic, strong)
    NSMutableDictionary<NSString *, AudioEngineSourceRegistration *> *sourceRegistrations;
@property (nonatomic, strong) AudioEngineInputRegistration *inputRegistration;
/// Identity of the live engine, attached to it. Set and cleared together with `audioEngine`.
@property (nonatomic, strong) AudioEngineToken *engineToken;

- (void)createAudioEngineIfNeeded;
- (void)resetTrackedGraph;
- (void)destroyAudioEnginePreservingSessionDeactivationState:(BOOL)preserveSessionDeactivationState;
- (BOOL)hasInput;
- (BOOL)hasActiveInput;
- (BOOL)hasSources;
- (BOOL)hasTrackedGraph;
- (AVAudioFormat *)currentInputConnectionFormat;
- (void)materializeSourceNodeWithId:(NSString *)sourceNodeId;
- (BOOL)materializeInputNodeIfNeeded;
- (void)connectVoiceProcessingIOOutput:(AVAudioFormat *)format;
- (void)applyVoiceProcessing;
- (void)materializeTrackedNodesIfNeeded;
- (void)releaseSuspendedInput;

- (AVAudioFormat *)liveInputFormat;
- (void)resetInputNode;
- (BOOL)mustRebuildBeforeStart;
- (void)rebuildGraphForCurrentHardware;
- (bool)startIfNecessary:(NSError **)error notifyingInput:(BOOL)notifyingInput;
- (bool)startEngine:(NSError **)error;
- (void)settleStateAfterFailedStart;
- (void)resumeAfterRebuild:(NSError **)error;
- (dispatch_block_t)inputNotificationBlock:(AudioEngineInputNotification)notification
                                     error:(NSError *)error;
- (AudioEngineInterruptionEndOutcome)rebuildAfterInterruption:(bool)shouldResume
                                                 readyToStart:(BOOL *)readyToStart
                                                        error:(NSError **)error;
- (AudioEngineInterruptionEndOutcome)startAfterInterruption:(NSError **)error;

@end

@implementation AudioEngine

static AudioEngine *_sharedInstance = nil;
static dispatch_once_t _sharedInstanceOnce;

- (void)createAudioEngineIfNeeded
{
  if (self.audioEngine != nil) {
    return;
  }

  self.audioEngine = [[AVAudioEngine alloc] init];
  self.engineToken = [AudioEngineToken attachToEngine:self.audioEngine];
}

- (void)destroyAudioEngine
{
  [self destroyAudioEnginePreservingSessionDeactivationState:NO];
}

- (BOOL)hasInput
{
  return self.inputRegistration != nil;
}

- (BOOL)hasActiveInput
{
  return [self hasInput] && !self.inputRegistration.suspended;
}

- (BOOL)hasSources
{
  return [self.sourceRegistrations count] > 0;
}

- (BOOL)hasTrackedGraph
{
  return [self hasInput] || [self hasSources];
}

- (void)destroyAudioEnginePreservingSessionDeactivationState:(BOOL)preserveSessionDeactivationState
{
  BOOL hadGraph = [self hasTrackedGraph];

  if (self.audioEngine != nil) {
    if ([self.audioEngine isRunning]) {
      [self.audioEngine stop];
    }

    [self.audioEngine reset];
  }

  self.engineToken = nil;
  self.audioEngine = nil;
  self.sourceNodes = [[NSMutableDictionary alloc] init];
  self.sourceFormats = [[NSMutableDictionary alloc] init];
  self.inputNode = nil;
  self.graphNeedsRebuild = hadGraph;
  _voiceProcessingApplied = NO;

  if (!preserveSessionDeactivationState) {
    self.sessionDeactivationInvalidatedGraph = false;
  }
}

+ (instancetype)sharedInstance
{
  dispatch_once(&_sharedInstanceOnce, ^{ _sharedInstance = [[AudioEngine alloc] init]; });
  return _sharedInstance;
}

- (instancetype)initForTesting
{
  return [self init];
}

+ (void)setSharedInstanceForTesting:(AudioEngine *)instance
{
  // Spends the token, so a later `sharedInstance` never replaces `instance`.
  dispatch_once(&_sharedInstanceOnce, ^{});
  _sharedInstance = instance;
}

- (instancetype)init
{
  if (self = [super init]) {
    [self resetTrackedGraph];
    self.sessionManager = [AudioSessionManager sharedInstance];
  }

  return self;
}

- (void)cleanup
{
  // outside of lock because it locks on its own
  (void)audioapi::ActiveRecorderHandle::global().stopAndReturnInfo();

  std::scoped_lock lock(_engineLock);
  [self destroyAudioEngine];
  [self resetTrackedGraph];

  [self.sessionManager setActive:false error:nil];
}

/// Forgets every source and the input, as in a newly created engine.
- (void)resetTrackedGraph
{
  self.state = AudioEngineState::AudioEngineStateIdle;
  self.sourceRegistrations = [[NSMutableDictionary alloc] init];
  self.sourceNodes = [[NSMutableDictionary alloc] init];
  self.sourceFormats = [[NSMutableDictionary alloc] init];
  self.inputRegistration = nil;
  self.inputNode = nil;
  self.graphNeedsRebuild = false;
  self.sessionDeactivationInvalidatedGraph = false;
}

- (void)notifyOutputRecoveryFailed
{
  NSMutableArray *blocks = [NSMutableArray array];
  for (AudioEngineSourceRegistration *reg in self.sourceRegistrations.allValues) {
    if (reg.onOutputRecoveryFailed != nil) {
      [blocks addObject:[reg.onOutputRecoveryFailed copy]];
    }
  }
  if (blocks.count == 0) {
    return;
  }

  // Invoke after the engine lock is released so player cleanup can detach nodes.
  dispatch_async(dispatch_get_main_queue(), ^{
    for (OnOutputRecoveryFailedBlock onOutputRecoveryFailed in blocks) {
      onOutputRecoveryFailed();
    }
  });
}

- (void)materializeSourceNodeWithId:(NSString *)sourceNodeId
{
  AudioEngineSourceRegistration *registration = self.sourceRegistrations[sourceNodeId];

  if (registration == nil || self.audioEngine == nil || self.sourceNodes[sourceNodeId] != nil) {
    return;
  }

  AVAudioFormat *format =
      [[AVAudioFormat alloc] initStandardFormatWithSampleRate:registration.sampleRate
                                                     channels:registration.channelCount];
  AVAudioSourceNode *sourceNode =
      [[AVAudioSourceNode alloc] initWithFormat:format renderBlock:registration.renderBlock];

  self.sourceNodes[sourceNodeId] = sourceNode;
  self.sourceFormats[sourceNodeId] = format;

  [self.audioEngine attachNode:sourceNode];
  [self.audioEngine connect:sourceNode to:self.audioEngine.mainMixerNode format:format];
}

/// @brief The input node's current output format, or nil when unusable. Lock held.
- (AVAudioFormat *)liveInputFormat
{
#ifdef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
  return nil;
#else
  if (self.audioEngine == nil || self.inputRegistration.suspended) {
    return nil;
  }

  AVAudioInputNode *engineInputNode = self.audioEngine.inputNode;

  if (engineInputNode == nil) {
    return nil;
  }

  AVAudioFormat *inputFormat = [engineInputNode outputFormatForBus:0];

  if (inputFormat == nil || inputFormat.sampleRate <= 0 || inputFormat.channelCount == 0) {
    return nil;
  }

  return inputFormat;
#endif
}

- (AVAudioFormat *)currentInputConnectionFormat
{
  AVAudioFormat *inputFormat = [self liveInputFormat];

  if (inputFormat == nil || inputFormat.sampleRate <= 0 || inputFormat.channelCount == 0) {
    return nil;
  }

  return inputFormat;
}

- (BOOL)materializeInputNodeIfNeeded
{
  if (![self hasActiveInput]) {
    return YES;
  }

#ifdef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
  return NO;
#else

  if (self.audioEngine == nil) {
    return NO;
  }

  if (self.inputNode != nil) {
    return YES;
  }

  [self applyVoiceProcessing];
  NSError *sessionError = nil;
  if (![self.sessionManager ensureActive:true error:&sessionError]) {
    [AudioAPIError fail:nil
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeSessionActivationFailed
                                         systemError:sessionError]];
    return NO;
  }

  AVAudioFormat *inputFormat = [self currentInputConnectionFormat];

  if (inputFormat == nil) {
    return NO;
  }

  if (_voiceProcessingApplied) {
    [self connectVoiceProcessingIOOutput:inputFormat];
  }

  self.inputNode =
      [[AVAudioSinkNode alloc] initWithReceiverBlock:self.inputRegistration.receiverBlock];
  [self.audioEngine attachNode:self.inputNode];
  [self.audioEngine connect:self.audioEngine.inputNode to:self.inputNode format:inputFormat];
  return YES;
#endif
}

/// @brief Connects the main mixer to the output in the input's format.
/// @note The voice-processing I/O unit runs both directions and needs matching formats;
/// with its output bus unconnected or implicitly formatted, the engine stops itself.
- (void)connectVoiceProcessingIOOutput:(AVAudioFormat *)format
{
  [self.audioEngine connect:self.audioEngine.mainMixerNode
                         to:self.audioEngine.outputNode
                     format:format];
}

// Apple's voice-processing I/O (echo cancellation, noise suppression, AGC) is
// opt-in per recorder. Without it, full-duplex apps (VoIP, voice agents) hear
// their own speaker output looped back into the microphone. Toggling it is only
// allowed while the engine is stopped, and it changes the hardware input format,
// so this has to run before the input connection format is read.
- (void)applyVoiceProcessing
{
#ifndef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
  BOOL wantsVoiceProcessing = self.inputRegistration.voiceProcessingEnabled &&
      ([self hasActiveInput] || self.inputNode != nil);

  // A freshly created engine has voice processing off, so for playback-only
  // graphs there is nothing to undo - and reading `inputNode` would needlessly
  // pull the microphone into the engine.
  if (!wantsVoiceProcessing && !_voiceProcessingApplied) {
    return;
  }

  if (self.audioEngine == nil) {
    return;
  }

  AVAudioInputNode *systemInputNode = self.audioEngine.inputNode;

  if (systemInputNode.isVoiceProcessingEnabled == wantsVoiceProcessing) {
    _voiceProcessingApplied = wantsVoiceProcessing;
    return;
  }

  if ([self.audioEngine isRunning]) {
    [self.audioEngine stop];
  }

  NSError *error = nil;

  if (![systemInputNode setVoiceProcessingEnabled:wantsVoiceProcessing error:&error]) {
    [AudioAPIError fail:nil
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeVoiceProcessingChangeFailed
                                         systemError:error]];
    return;
  }

  _voiceProcessingApplied = wantsVoiceProcessing;
#endif
}

- (void)materializeTrackedNodesIfNeeded
{
  [self applyVoiceProcessing];

  NSArray<NSString *> *sourceNodeIds =
      [[self.sourceRegistrations allKeys] sortedArrayUsingSelector:@selector(compare:)];
  for (NSString *sourceNodeId in sourceNodeIds) {
    [self materializeSourceNodeWithId:sourceNodeId];
  }

  [self materializeInputNodeIfNeeded];
}

- (NSString *)attachSourceNodeWithRenderBlock:(AVAudioSourceNodeRenderBlock)renderBlock
                                   sampleRate:(float)sampleRate
                                 channelCount:(AVAudioChannelCount)channelCount
                       onOutputRecoveryFailed:(OnOutputRecoveryFailedBlock)onOutputRecoveryFailed
{
  std::scoped_lock lock(_engineLock);
  [self createAudioEngineIfNeeded];

  NSString *sourceNodeId = [[NSUUID UUID] UUIDString];
  AudioEngineSourceRegistration *registration = [[AudioEngineSourceRegistration alloc] init];
  registration.renderBlock = renderBlock;
  registration.sampleRate = sampleRate;
  registration.channelCount = channelCount;
  registration.onOutputRecoveryFailed = onOutputRecoveryFailed;

  self.sourceRegistrations[sourceNodeId] = registration;
  [self materializeSourceNodeWithId:sourceNodeId];

  return sourceNodeId;
}

- (BOOL)detachSourceNodeWithId:(NSString *)sourceNodeId
{
  std::scoped_lock lock(_engineLock);
  AVAudioSourceNode *sourceNode = self.sourceNodes[sourceNodeId];

  if (self.sourceRegistrations[sourceNodeId] == nil) {
    AUDIO_LOG_WARNING("No source node found with ID: %{public}@", sourceNodeId);
    return NO;
  }

  if (sourceNode != nil && self.audioEngine != nil) {
    [self.audioEngine detachNode:sourceNode];
  }

  [self.sourceRegistrations removeObjectForKey:sourceNodeId];
  [self.sourceNodes removeObjectForKey:sourceNodeId];
  [self.sourceFormats removeObjectForKey:sourceNodeId];

  if (self.inputRegistration.suspended && self.inputNode != nil && ![self hasSources] &&
      self.state != AudioEngineState::AudioEngineStateInterrupted) {
    [self releaseSuspendedInput];
  }

  if (![self hasTrackedGraph]) {
    self.graphNeedsRebuild = false;
  }
  return YES;
}

- (void)attachInputNodeWithReceiverBlock:(AVAudioSinkNodeReceiverBlock)receiverBlock
                  voiceProcessingEnabled:(BOOL)voiceProcessingEnabled
                     onInputNotification:(AudioEngineInputNotificationBlock)onInputNotification
{
  std::scoped_lock lock(_engineLock);
  [self createAudioEngineIfNeeded];

  if (self.inputRegistration != nil || self.inputNode != nil) {
    [self resetInputNode];
  }

  AudioEngineInputRegistration *registration = [[AudioEngineInputRegistration alloc] init];
  registration.receiverBlock = receiverBlock;
  registration.voiceProcessingEnabled = voiceProcessingEnabled;
  registration.onInputNotification = onInputNotification;
  self.inputRegistration = registration;

  [self materializeInputNodeIfNeeded];
}

- (void)resetInputNode
{
  if (self.inputRegistration == nil && self.inputNode == nil) {
    return;
  }

  if (self.inputNode != nil && self.audioEngine != nil) {
    [self.audioEngine detachNode:self.inputNode];
  }

  self.inputRegistration = nil;
  self.inputNode = nil;

  if (![self hasTrackedGraph]) {
    self.graphNeedsRebuild = false;
  }
}

- (void)detachInputNode
{
  std::scoped_lock lock(_engineLock);
  [self resetInputNode];
}

- (AVAudioFormat *)getLiveInputFormat
{
  std::scoped_lock lock(_engineLock);
  return [self liveInputFormat];
}

- (bool)onInterruptionBegin
{
  std::scoped_lock lock(_engineLock);
  AUDIO_LOG_TRACE_FUNCTION();

  if (self.state != AudioEngineState::AudioEngineStateRunning) {
    AUDIO_LOG_DEBUG(
        "onInterruptionBegin ignored engineState=%{public}s engineRunning=%{public}s",
        audioEngineStateName(self.state),
        logBool(self.audioEngine != nil && [self.audioEngine isRunning]));
    return false;
  }

  self.state = AudioEngineState::AudioEngineStateInterrupted;
  AUDIO_LOG_DEBUG(
      "onInterruptionBegin engineState=running -> interrupted engineRunning=%{public}s",
      logBool(self.audioEngine != nil && [self.audioEngine isRunning]));
  return true;
}

- (void)onSessionDeactivated
{
  std::scoped_lock lock(_engineLock);
  AUDIO_LOG_TRACE_FUNCTION();
  BOOL hadTrackedGraph = [self hasTrackedGraph];
  BOOL hadActiveState = self.state != AudioEngineState::AudioEngineStateIdle;

  if (!hadActiveState && !hadTrackedGraph) {
    AUDIO_LOG_DEBUG(
        "onSessionDeactivated ignored engineState=%{public}s", audioEngineStateName(self.state));
    return;
  }

  self.sessionDeactivationInvalidatedGraph = true;

  if (hadTrackedGraph) {
    self.graphNeedsRebuild = true;
  }

  if (self.audioEngine != nil && [self.audioEngine isRunning]) {
    [self.audioEngine pause];
  }

  self.state = AudioEngineState::AudioEngineStatePaused;
  AUDIO_LOG_DEBUG(
      "onSessionDeactivated engineState=%{public}s graphNeedsRebuild=%{public}s sessionDeactivationInvalidatedGraph=%{public}s",
      audioEngineStateName(self.state),
      logBool(self.graphNeedsRebuild),
      logBool(self.sessionDeactivationInvalidatedGraph));
}

- (void)markSessionDeactivationInvalidatedGraph
{
  std::scoped_lock lock(_engineLock);
  self.sessionDeactivationInvalidatedGraph = YES;
}

- (void)markGraphNeedsRebuild
{
  std::scoped_lock lock(_engineLock);
  AUDIO_LOG_TRACE_FUNCTION();
  self.graphNeedsRebuild = true;
  AUDIO_LOG_DEBUG(
      "markGraphNeedsRebuild engineState=%{public}s graphNeedsRebuild=true",
      audioEngineStateName(self.state));
}

- (void)onRouteChange
{
  std::scoped_lock lock(_engineLock);
  if (![self hasTrackedGraph] || self.state == AudioEngineState::AudioEngineStateRunning) {
    return;
  }

  self.graphNeedsRebuild = true;
}

// According to <https://developer.apple.com/documentation/avfaudio/avaudiosession/interruptionoptions/shouldresume>:
// * `shouldResume` only refers to resuming the playback.
// * We choose to resume recording unconditionally (but see below).
// Below decision tree reflects this policy.
// On the long term it would be useful to make this policy configurable.
static BOOL
shouldEngineResumeAfterInterruption(BOOL shouldPlaybackResume, BOOL hasInput, BOOL hasSources)
{
  if (hasInput) {
    if (hasSources) {
      if (shouldPlaybackResume) {
        // Resume recording and playback.
        return YES;
      } else {
        // TODO: Ideally, we would only resume recording and not playback,
        // but it would be complex to implement and the usecase is not common,
        // therefore not resuming the engine is safer.
        return NO;
      }
    } else {
      // There is only recording to resume.
      return YES;
    }
  } else {
    // There is only playback to resume.
    return hasSources && shouldPlaybackResume;
  }
}

- (AudioEngineInterruptionEndOutcome)onInterruptionEnd:(bool)shouldResume
{
  AUDIO_LOG_TRACE("onInterruptionEnd shouldResume=%{public}s", logBool(shouldResume));

  AudioEngineInterruptionEndOutcome outcome;
  BOOL readyToStart = NO;
  NSError *recoveryError = nil;
  dispatch_block_t notifyInput = nil;

  {
    std::scoped_lock lock(_engineLock);
    outcome = [self rebuildAfterInterruption:shouldResume
                                readyToStart:&readyToStart
                                       error:&recoveryError];

    if (outcome == AudioEngineInterruptionEndOutcomePaused || readyToStart) {
      notifyInput = [self inputNotificationBlock:AudioEngineInputNotificationHardwareChanged
                                           error:nil];
    } else if (recoveryError != nil) {
      notifyInput = [self inputNotificationBlock:AudioEngineInputNotificationRecoveryFailed
                                           error:recoveryError];
    }
  }

  // Before starting: the input's consumers must match the new format before the first render.
  if (notifyInput != nil) {
    notifyInput();
  }

  if (!readyToStart) {
    AUDIO_LOG_DEBUG(
        "onInterruptionEnd outcome=%{public}s readyToStart=false notifiedInput=%{public}s engineState=%{public}s",
        audioEngineInterruptionEndOutcomeName(outcome),
        logBool(notifyInput != nil),
        audioEngineStateName([self getState]));
    return outcome;
  }

  dispatch_block_t notifyRecoveryFailed = nil;

  {
    std::scoped_lock lock(_engineLock);
    outcome = [self startAfterInterruption:&recoveryError];
    AUDIO_LOG_DEBUG(
        "onInterruptionEnd outcome=%{public}s readyToStart=true notifiedInput=true engineState=%{public}s",
        audioEngineInterruptionEndOutcomeName(outcome),
        audioEngineStateName(self.state));

    if (recoveryError != nil) {
      notifyRecoveryFailed = [self inputNotificationBlock:AudioEngineInputNotificationRecoveryFailed
                                                    error:recoveryError];
    }
  }

  if (notifyRecoveryFailed != nil) {
    notifyRecoveryFailed();
  }

  return outcome;
}

/// @brief Rebuilds an interrupted engine for resuming, or leaves it `Paused` when policy says
/// not to. Lock held.
/// @discussion Sets @p readyToStart when the rebuilt engine should be started; the returned
/// outcome is final only when it is not set.
/// Sets @p error when the engine stays `Interrupted` because the rebuild failed.
- (AudioEngineInterruptionEndOutcome)rebuildAfterInterruption:(bool)shouldResume
                                                 readyToStart:(BOOL *)readyToStart
                                                        error:(NSError **)error
{
  *readyToStart = NO;

  AUDIO_LOG_TRACE_FUNCTION();
  AUDIO_LOG_DEBUG(
      "rebuildAfterInterruption engineState=%{public}s shouldResume=%{public}s hasInput=%{public}s hasSources=%{public}s graphNeedsRebuild=%{public}s sessionDeactivationInvalidatedGraph=%{public}s engineRunning=%{public}s",
      audioEngineStateName(self.state),
      logBool(shouldResume),
      logBool([self hasInput]),
      logBool([self hasSources]),
      logBool(self.graphNeedsRebuild),
      logBool(self.sessionDeactivationInvalidatedGraph),
      logBool(self.audioEngine != nil && [self.audioEngine isRunning]));

  if (self.state != AudioEngineState::AudioEngineStateInterrupted) {
    return AudioEngineInterruptionEndOutcomeNoOp;
  }

  const BOOL resumeEngine =
      shouldEngineResumeAfterInterruption(shouldResume, [self hasActiveInput], [self hasSources]);
  AUDIO_LOG_DEBUG("rebuildAfterInterruption resumeEngine=%{public}s", logBool(resumeEngine));

  if (!resumeEngine) {
    [self stopEngine];
    [self rebuildAudioEngine];
    self.state = AudioEngineState::AudioEngineStatePaused;
    return AudioEngineInterruptionEndOutcomePaused;
  }

  NSError *activationError = nil;
  if (![self.sessionManager ensureActive:true error:&activationError]) {
    [AudioAPIError fail:error
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeSessionActivationFailed
                                         systemError:activationError]];
    return AudioEngineInterruptionEndOutcomeStillInterrupted;
  }

  [self stopEngine];
  [self rebuildAudioEngine];

  if ([self hasActiveInput] && self.inputNode == nil) {
    [AudioAPIError fail:error
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeInputFormatUnavailable]];
    self.state = AudioEngineState::AudioEngineStateInterrupted;
    return AudioEngineInterruptionEndOutcomeStillInterrupted;
  }

  // Still Interrupted: startAfterInterruption: runs only if nothing else claimed the engine.
  self.state = AudioEngineState::AudioEngineStateInterrupted;
  *readyToStart = YES;
  AUDIO_LOG_DEBUG(
      "rebuildAfterInterruption readyToStart engineState=%{public}s inputNode=%{public}s",
      audioEngineStateName(self.state),
      logBool(self.inputNode != nil));
  return AudioEngineInterruptionEndOutcomeStillInterrupted;
}

/// @brief Starts the engine rebuilt by rebuildAfterInterruption:, unless it was stopped or
/// started meanwhile. Lock held.
- (AudioEngineInterruptionEndOutcome)startAfterInterruption:(NSError **)error
{
  AUDIO_LOG_TRACE_FUNCTION();
  AUDIO_LOG_DEBUG(
      "startAfterInterruption engineState=%{public}s engineRunning=%{public}s",
      audioEngineStateName(self.state),
      logBool(self.audioEngine != nil && [self.audioEngine isRunning]));

  if (self.state == AudioEngineState::AudioEngineStateRunning && [self.audioEngine isRunning]) {
    return AudioEngineInterruptionEndOutcomeRunning;
  }

  if (self.state != AudioEngineState::AudioEngineStateInterrupted) {
    AUDIO_LOG_DEBUG(
        "startAfterInterruption no-op engineState=%{public}s", audioEngineStateName(self.state));
    return AudioEngineInterruptionEndOutcomeNoOp;
  }

  NSError *startError = nil;
  [self.audioEngine prepare];

  if (![self.audioEngine startAndReturnError:&startError]) {
    [AudioAPIError fail:error
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeEngineStartFailed
                                         systemError:startError]];
    return AudioEngineInterruptionEndOutcomeStillInterrupted;
  }

  self.state = AudioEngineState::AudioEngineStateRunning;
  self.sessionDeactivationInvalidatedGraph = false;
  return AudioEngineInterruptionEndOutcomeRunning;
}

/// @brief The registered input's handler bound to @p notification, or nil without one.
/// @discussion Run it only after releasing `_engineLock`: the handler calls back into the engine.
// TODO: replace the returned blocks with explicit post-lock effects in the engine refactor.
- (dispatch_block_t)inputNotificationBlock:(AudioEngineInputNotification)notification
                                     error:(NSError *)error
{
  AudioEngineInputNotificationBlock handler = self.inputRegistration.onInputNotification;

  if (handler == nil || self.inputRegistration.suspended) {
    return nil;
  }

  return ^{ handler(notification, error); };
}

- (AudioEngineState)getState
{
  std::scoped_lock lock(_engineLock);
  return self.state;
}

- (bool)isEngineRunning
{
  std::scoped_lock lock(_engineLock);
  return self.audioEngine != nil && [self.audioEngine isRunning];
}

- (bool)isInUse
{
  std::scoped_lock lock(_engineLock);
  return [self hasTrackedGraph] || self.audioEngine != nil;
}

- (bool)isInputActive
{
  std::scoped_lock lock(_engineLock);
  return [self hasActiveInput];
}

- (bool)isInputInterrupted
{
  std::scoped_lock lock(_engineLock);
  return self.state == AudioEngineState::AudioEngineStateInterrupted && [self hasActiveInput];
}

- (bool)isCurrentEngineToken:(AudioEngineToken *)token
{
  std::scoped_lock lock(_engineLock);
  return token != nil && token == self.engineToken;
}

/// @brief Starts the rebuilt engine, unless it was paused, stopped or started meanwhile. Lock held.
- (void)resumeAfterRebuild:(NSError **)error
{
  if (self.state != AudioEngineState::AudioEngineStateRunning || ![self hasTrackedGraph] ||
      [self.audioEngine isRunning]) {
    return;
  }

  if (![self startEngine:error]) {
    [self settleStateAfterFailedStart];
    [self notifyOutputRecoveryFailed];
  }
}

/// @brief True when the graph may no longer match the hardware: interrupted, session
/// deactivated, or hardware changed while stopped.
- (BOOL)mustRebuildBeforeStart
{
  return self.state == AudioEngineState::AudioEngineStateInterrupted || self.graphNeedsRebuild ||
      self.sessionDeactivationInvalidatedGraph;
}

/// @brief Stops the engine if running, rebuilds it, and forgets a past session deactivation;
/// leaves it stopped. Lock held.
/// @discussion Never starts, so rebuilding and starting cannot recurse into each other.
- (void)rebuildGraphForCurrentHardware
{
  if ([self.audioEngine isRunning]) {
    [self.audioEngine stop];
  }

  [self rebuildAudioEngine];
  self.sessionDeactivationInvalidatedGraph = false;
}

/// @brief After a failed start: `Paused` with a tracked graph, `Idle` without one.
/// @discussion `Interrupted` is kept: the interruption-end path and the foreground retry
/// recover only from that state.
- (void)settleStateAfterFailedStart
{
  if (self.state == AudioEngineState::AudioEngineStateInterrupted) {
    return;
  }

  self.state = [self hasTrackedGraph] ? AudioEngineState::AudioEngineStatePaused
                                      : AudioEngineState::AudioEngineStateIdle;
}

/// @brief Destroys the engine and creates a new one with the tracked graph, left stopped. Lock held.
- (void)rebuildAudioEngine
{
  [self destroyAudioEnginePreservingSessionDeactivationState:YES];
  [self createAudioEngineIfNeeded];

  [self materializeTrackedNodesIfNeeded];
  // An input left unattached because the session would not activate keeps reading 0 Hz on this
  // engine even once the session is active, so only a later rebuild can attach it.
  self.graphNeedsRebuild = [self hasActiveInput] && self.inputNode == nil;
}

- (bool)startEngine:(NSError **)outError
{
  if (self.audioEngine != nil && [self.audioEngine isRunning] &&
      self.state == AudioEngineState::AudioEngineStateRunning) {
    return true;
  }

  [self createAudioEngineIfNeeded];

  NSError *activationError = nil;
  if (![self.sessionManager ensureActive:true error:&activationError]) {
    [AudioAPIError fail:outError
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeSessionActivationFailed
                                         systemError:activationError]];
    return false;
  }

  // Never rebuilds; callers check `mustRebuildBeforeStart` first.
  [self materializeTrackedNodesIfNeeded];

  if ([self hasActiveInput] && self.inputNode == nil) {
    [AudioAPIError fail:outError
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeInputFormatUnavailable]];
    return false;
  }

  [self.audioEngine prepare];
  NSError *startError = nil;
  if (![self.audioEngine startAndReturnError:&startError]) {
    [AudioAPIError fail:outError
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeEngineStartFailed
                                         systemError:startError]];
    return false;
  }

  self.state = AudioEngineState::AudioEngineStateRunning;
  self.sessionDeactivationInvalidatedGraph = false;
  return true;
}

- (void)stopEngine
{
  if (self.state == AudioEngineState::AudioEngineStateIdle) {
    return;
  }

  if (self.audioEngine != nil && [self.audioEngine isRunning]) {
    [self.audioEngine stop];
  }

  self.state = AudioEngineState::AudioEngineStateIdle;
}

- (bool)startIfNecessary:(NSError **)error
{
  return [self startIfNecessary:error notifyingInput:YES];
}

- (bool)startInputIfNecessary:(NSError **)error
{
  // The input calls this while its recorder holds the recorder's control mutex, and the
  // notification handler takes that mutex: notifying from here would deadlock. The input reads
  // the new format itself once this returns.
  return [self startIfNecessary:error notifyingInput:NO];
}

/// @brief Starts the engine, rebuilding the graph first when the hardware changed.
/// @discussion With @p notifyingInput, a rebuild is reported to the registered input before the
/// engine starts, outside the lock.
- (bool)startIfNecessary:(NSError **)error notifyingInput:(BOOL)notifyingInput
{
  std::unique_lock lock(_engineLock);
  if (self.state == AudioEngineState::AudioEngineStateRunning && self.audioEngine != nil &&
      [self.audioEngine isRunning]) {
    [self materializeTrackedNodesIfNeeded];
    return true;
  }

  if (![self hasTrackedGraph]) {
    [AudioAPIError fail:error with:[AudioAPIError errorWithCode:AudioAPIErrorCodeEngineHasNoGraph]];
    return false;
  }

  if ([self mustRebuildBeforeStart]) {
    [self rebuildGraphForCurrentHardware];
    dispatch_block_t notifyInput = nil;
    if (notifyingInput) {
      notifyInput = [self inputNotificationBlock:AudioEngineInputNotificationHardwareChanged
                                           error:nil];
    }
    // TODO: refactor lock-aware operations and communication between engine-recorder-player-manager
    if (notifyInput != nil) {
      lock.unlock();
      notifyInput();
      lock.lock();
    }
  }

  if ([self startEngine:error]) {
    return true;
  }

  [self settleStateAfterFailedStart];
  return false;
}

- (void)suspendInput
{
  std::scoped_lock lock(_engineLock);

  if (![self hasActiveInput]) {
    return;
  }

  self.inputRegistration.suspended = YES;

  // An interrupted engine is rebuilt only when the interruption ends
  if (self.state == AudioEngineState::AudioEngineStateInterrupted || self.audioEngine == nil) {
    return;
  }

  if (self.state == AudioEngineState::AudioEngineStateRunning && [self hasSources]) {
    return;
  }

  [self releaseSuspendedInput];
}

/// @brief Rebuilds the graph without the suspended input, which closes the microphone and
/// switches voice processing off; a running engine is left `Paused`. Lock held.
- (void)releaseSuspendedInput
{
  const BOOL wasRunning = self.state == AudioEngineState::AudioEngineStateRunning;

  [self rebuildAudioEngine];

  if (wasRunning) {
    self.state = AudioEngineState::AudioEngineStatePaused;
  }
}

- (bool)resumeInput:(NSError **)error
{
  BOOL wasPlaying = NO;
  BOOL wasSuspended = NO;

  {
    std::scoped_lock lock(_engineLock);
    wasPlaying = self.state == AudioEngineState::AudioEngineStateRunning && [self hasSources];
    wasSuspended = self.inputRegistration.suspended;

    if (wasSuspended) {
      self.inputRegistration.suspended = NO;
      const BOOL sinkStillRunning = self.inputNode != nil &&
          self.state == AudioEngineState::AudioEngineStateRunning && [self.audioEngine isRunning];

      if (!sinkStillRunning) {
        if ([self.audioEngine isRunning]) {
          [self.audioEngine stop];
        }

        self.graphNeedsRebuild = true;
      }
    }
  }

  if ([self startInputIfNecessary:error]) {
    return true;
  }

  std::scoped_lock lock(_engineLock);
  // The recorder stays paused after a refused resume, so a later engine restart must not start
  // capture behind it.
  self.inputRegistration.suspended = wasSuspended;
  if (wasPlaying) {
    [self notifyOutputRecoveryFailed];
  }

  return false;
}

- (void)stopIfNecessary
{
  std::scoped_lock lock(_engineLock);
  const BOOL wasInterrupted = self.state == AudioEngineState::AudioEngineStateInterrupted;
  [self stopEngine];

  // Callers stop in order to start again. If that start is refused, the end of the interruption
  // must still find an interrupted engine, or it would not resume the playback that was running.
  if (wasInterrupted) {
    self.state = AudioEngineState::AudioEngineStateInterrupted;
  }
}

- (void)stopIfPossible
{
  std::scoped_lock lock(_engineLock);

  if ([self hasInput] || [self hasSources]) {
    return;
  }

  if (self.state != AudioEngineState::AudioEngineStateIdle) {
    [self stopEngine];
  }
}

- (void)restartAudioEngine
{
  BOOL shouldResume = NO;
  dispatch_block_t notifyInput = nil;

  {
    std::scoped_lock lock(_engineLock);

    // The engine is created lazily on first node attach. Apps that only use
    // session management and notifications never have one, and a system-driven
    // restart (media services reset, configuration change) must not create it.
    if (![self hasTrackedGraph] && self.audioEngine == nil) {
      return;
    }

    shouldResume = self.state == AudioEngineState::AudioEngineStateRunning;
    [self rebuildGraphForCurrentHardware];

    if (shouldResume) {
      notifyInput = [self inputNotificationBlock:AudioEngineInputNotificationHardwareChanged
                                           error:nil];
    }
  }

  // Before starting: the input's consumers must match the new format before the first render.
  if (notifyInput != nil) {
    notifyInput();
  }

  if (!shouldResume) {
    return;
  }

  NSError *recoveryError = nil;
  dispatch_block_t notifyRecoveryFailed = nil;

  {
    std::scoped_lock lock(_engineLock);
    [self resumeAfterRebuild:&recoveryError];

    if (recoveryError != nil) {
      notifyRecoveryFailed = [self inputNotificationBlock:AudioEngineInputNotificationRecoveryFailed
                                                    error:recoveryError];
    }
  }

  if (notifyRecoveryFailed != nil) {
    notifyRecoveryFailed();
  }
}

- (void)logAudioEngineState
{
#if defined(DEBUG) && DEBUG
  std::scoped_lock lock(_engineLock);
  AVAudioSession *session = [AVAudioSession sharedInstance];

  AUDIO_LOG_DEBUG(
      "Engine isRunning: %{public}s, isInManualRenderingMode: %{public}s",
      self.audioEngine.isRunning ? "true" : "false",
      self.audioEngine.isInManualRenderingMode ? "true" : "false");

  AUDIO_LOG_DEBUG(
      "Session category: %{public}@, mode: %{public}@, sampleRate: %f Hz, IO buffer duration: %f s",
      session.category,
      session.mode,
      session.sampleRate,
      session.IOBufferDuration);

  AVAudioSessionRouteDescription *route = session.currentRoute;

  for (AVAudioSessionPortDescription *output in route.outputs) {
    AUDIO_LOG_DEBUG("Route output: %{public}@ (%{public}@)", output.portType, output.portName);
  }

  for (AVAudioSessionPortDescription *input in route.inputs) {
    AUDIO_LOG_DEBUG("Route input: %{public}@ (%{public}@)", input.portType, input.portName);
  }

  AVAudioFormat *format = [self.audioEngine.outputNode inputFormatForBus:0];
  AUDIO_LOG_DEBUG(
      "Engine output format: %.0f Hz, %u channels", format.sampleRate, format.channelCount);
#endif
}

@end
