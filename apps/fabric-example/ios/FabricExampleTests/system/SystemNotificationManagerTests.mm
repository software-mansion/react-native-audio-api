#import <XCTest/XCTest.h>

#import <objc/runtime.h>
#import "../FakeEventDispatcher.h"

#import <audioapi/events/AudioEvent.h>
#import <audioapi/events/AudioEventPayload.h>
#import <audioapi/ios/system/AudioEngine+Testing.h>
#import <audioapi/ios/system/AudioEngineToken.h>
#import <audioapi/ios/system/AudioSessionManager+Testing.h>
#import <audioapi/ios/system/SystemNotificationManager.h>

/// Runs a block while it is being deallocated, when AVFAudio may still post about an engine.
@interface DeallocatingAudioEngine : AVAudioEngine

@property (nonatomic, copy) void (^onDealloc)(__unsafe_unretained AVAudioEngine *engine);

@end

@implementation DeallocatingAudioEngine

- (void)dealloc
{
  if (self.onDealloc != nil) {
    self.onDealloc(self);
  }
}

@end

@interface SystemNotificationManager (TestingPrivate)

- (void)handleInterruption:(NSNotification *)notification;
- (void)handleSecondaryAudio:(NSNotification *)notification;
- (void)handleRouteChange:(NSNotification *)notification;
- (void)handleMediaServicesReset:(NSNotification *)notification;
- (void)handleEngineConfigurationChange:(NSNotification *)notification;
- (void)handleWillEnterForeground:(NSNotification *)notification;
- (void)handleDidBecomeActive:(NSNotification *)notification;
- (void)startPollingSecondaryAudioHint;
- (void)stopPollingSecondaryAudioHint;
- (void)checkSecondaryAudioHint;

@end

@interface FakeNotificationCenter : NSObject

@property (nonatomic, assign) NSInteger addObserverCallCount;
@property (nonatomic, assign) NSInteger removeObserverCallCount;
@property (nonatomic, strong) NSMutableArray<id> *addedNotificationNames;
@property (nonatomic, strong) NSMutableArray<id> *removedNotificationNames;

@end

@implementation FakeNotificationCenter

- (instancetype)init
{
  if (self = [super init]) {
    self.addedNotificationNames = [[NSMutableArray alloc] init];
    self.removedNotificationNames = [[NSMutableArray alloc] init];
  }

  return self;
}

- (void)addObserver:(id)observer
           selector:(SEL)aSelector
               name:(NSNotificationName)aName
             object:(id)anObject
{
  self.addObserverCallCount += 1;
  [self.addedNotificationNames addObject:aName ?: [NSNull null]];
}

- (void)removeObserver:(id)observer name:(NSNotificationName)aName object:(id)anObject
{
  self.removeObserverCallCount += 1;
  [self.removedNotificationNames addObject:aName ?: [NSNull null]];
}

@end

@interface FakeSharedAVAudioSession : NSObject

@property (nonatomic, assign) BOOL secondaryAudioShouldBeSilencedHint;
@property (nonatomic, assign) float outputVolume;
@property (nonatomic, assign) NSInteger addObserverCallCount;
@property (nonatomic, assign) NSInteger removeObserverCallCount;
@property (nonatomic, copy) NSString *lastAddedKeyPath;
@property (nonatomic, assign) NSKeyValueObservingOptions lastAddedOptions;
@property (nonatomic, assign) void *lastAddedContext;

@end

@implementation FakeSharedAVAudioSession

- (void)addObserver:(NSObject *)observer
         forKeyPath:(NSString *)keyPath
            options:(NSKeyValueObservingOptions)options
            context:(void *)context
{
  self.addObserverCallCount += 1;
  self.lastAddedKeyPath = keyPath;
  self.lastAddedOptions = options;
  self.lastAddedContext = context;
}

- (void)removeObserver:(NSObject *)observer forKeyPath:(NSString *)keyPath context:(void *)context
{
  self.removeObserverCallCount += 1;
}

@end

@interface SNMFakeAudioEngine : AudioEngine

@property (nonatomic, assign) NSInteger interruptionBeginCallCount;
@property (nonatomic, assign) NSInteger interruptionEndCallCount;
@property (nonatomic, assign) NSInteger restartAudioEngineCallCount;
@property (nonatomic, assign) BOOL lastShouldResume;
@property (nonatomic, assign) BOOL fakeHasInputRegistration;
@property (nonatomic, assign) BOOL fakeIsInputActive;
@property (nonatomic, assign) BOOL interruptionBeginAccepted;
@property (nonatomic, assign) AudioEngineInterruptionEndOutcome interruptionEndOutcome;

@end

@implementation SNMFakeAudioEngine

- (bool)onInterruptionBegin
{
  self.interruptionBeginCallCount += 1;
  if (self.interruptionBeginAccepted) {
    self.state = AudioEngineStateInterrupted;
  }
  return self.interruptionBeginAccepted;
}

- (AudioEngineInterruptionEndOutcome)onInterruptionEnd:(bool)shouldResume
{
  self.interruptionEndCallCount += 1;
  self.lastShouldResume = shouldResume;

  switch (self.interruptionEndOutcome) {
    case AudioEngineInterruptionEndOutcomeRunning:
      self.state = AudioEngineStateRunning;
      break;
    case AudioEngineInterruptionEndOutcomePaused:
      self.state = AudioEngineStatePaused;
      break;
    case AudioEngineInterruptionEndOutcomeStillInterrupted:
      self.state = AudioEngineStateInterrupted;
      break;
    case AudioEngineInterruptionEndOutcomeNoOp:
      break;
  }

  return self.interruptionEndOutcome;
}

- (void)restartAudioEngine
{
  self.restartAudioEngineCallCount += 1;
}

- (bool)hasInputRegistration
{
  return self.fakeHasInputRegistration;
}

- (bool)isInputActive
{
  return self.fakeIsInputActive;
}

- (bool)isInputInterrupted
{
  return self.fakeIsInputActive && self.state == AudioEngineStateInterrupted;
}

/// The engine is created lazily, so a fresh fake reads as not in use and the manager would
/// ignore every notification meant for it.
- (bool)isInUse
{
  return true;
}

/// A fake never owns the AVAudioEngine a notification carries, so without this the manager
/// would drop every configuration change as belonging to another engine.
- (bool)isCurrentEngineToken:(AudioEngineToken *)token
{
  return true;
}

@end

@interface SNMFakeAudioSessionManager : AudioSessionManager

@property (nonatomic, assign) NSInteger markInactiveCallCount;
@property (nonatomic, assign) NSInteger ensureActiveCallCount;
@property (nonatomic, assign) BOOL lastEnsureActiveForce;

@end

@implementation SNMFakeAudioSessionManager

- (void)markInactive
{
  self.markInactiveCallCount += 1;
  self.isActive = false;
}

- (bool)ensureActive:(bool)force error:(NSError **)error
{
  self.ensureActiveCallCount += 1;
  self.lastEnsureActiveForce = force;

  if (error != nil) {
    *error = nil;
  }

  self.isActive = true;
  return true;
}

@end

@interface CapturedSystemEvent : NSObject

@property (nonatomic, assign) NSInteger eventInvocationCount;
@property (nonatomic, assign) NSInteger lastEventNameRaw;
@property (nonatomic, strong) NSDictionary *lastEventBody;
@property (nonatomic, strong) NSMutableArray<NSDictionary *> *interruptionBodies;

- (void)resetCapturedEvent;
- (void)invokeHandlerWithEventName:(audioapi::AudioEvent)eventName
                           payload:(audioapi::AudioEventPayload)payload;

@end

@implementation CapturedSystemEvent

- (void)resetCapturedEvent
{
  self.eventInvocationCount = 0;
  self.lastEventNameRaw = -1;
  self.lastEventBody = nil;
  self.interruptionBodies = [NSMutableArray array];
}

- (void)invokeHandlerWithEventName:(audioapi::AudioEvent)eventName
                           payload:(audioapi::AudioEventPayload)payload
{
  self.eventInvocationCount += 1;
  self.lastEventNameRaw = static_cast<NSInteger>(eventName);

  if (const auto *doublePayload = std::get_if<audioapi::DoubleValuePayload>(&payload)) {
    self.lastEventBody = @{@"value" : @(doublePayload->value)};
    return;
  }

  if (const auto *interruptionPayload = std::get_if<audioapi::InterruptionPayload>(&payload)) {
    self.lastEventBody = @{
      @"type" : [NSString stringWithUTF8String:interruptionPayload->type.c_str()],
      @"shouldResume" : @(interruptionPayload->shouldResume),
      @"source" : [NSString stringWithUTF8String:interruptionPayload->source.c_str()],
    };
    [self.interruptionBodies addObject:self.lastEventBody];
    return;
  }

  if (const auto *stringPayload = std::get_if<audioapi::StringPayload>(&payload)) {
    NSString *key = [NSString stringWithUTF8String:stringPayload->name.c_str()];
    NSString *value = [NSString stringWithUTF8String:stringPayload->reason.c_str()];
    self.lastEventBody = @{key : value};
    return;
  }

  self.lastEventBody = @{};
}

@end

static id gFakeSharedAudioSession = nil;
static BOOL gSharedAudioSessionSwizzled = NO;

@interface AVAudioSession (SystemNotificationManagerTests)

+ (id)rna_test_sharedInstance;

@end

@implementation AVAudioSession (SystemNotificationManagerTests)

+ (id)rna_test_sharedInstance
{
  if (gFakeSharedAudioSession != nil) {
    return gFakeSharedAudioSession;
  }

  return [self rna_test_sharedInstance];
}

@end

static void SetFakeSharedAudioSession(id fakeSharedAudioSession)
{
  Method originalMethod = class_getClassMethod([AVAudioSession class], @selector(sharedInstance));
  Method swizzledMethod =
      class_getClassMethod([AVAudioSession class], @selector(rna_test_sharedInstance));

  if (!gSharedAudioSessionSwizzled) {
    method_exchangeImplementations(originalMethod, swizzledMethod);
    gSharedAudioSessionSwizzled = YES;
  }

  gFakeSharedAudioSession = fakeSharedAudioSession;
}

static void ClearFakeSharedAudioSession(void)
{
  if (gSharedAudioSessionSwizzled) {
    Method originalMethod = class_getClassMethod([AVAudioSession class], @selector(sharedInstance));
    Method swizzledMethod =
        class_getClassMethod([AVAudioSession class], @selector(rna_test_sharedInstance));
    method_exchangeImplementations(originalMethod, swizzledMethod);
    gSharedAudioSessionSwizzled = NO;
  }

  gFakeSharedAudioSession = nil;
}

@interface SystemNotificationManagerTests : XCTestCase

@property (nonatomic, strong) SystemNotificationManager *manager;
@property (nonatomic, strong) CapturedSystemEvent *capturedEvent;
@property (nonatomic, strong) SNMFakeAudioEngine *fakeAudioEngine;
@property (nonatomic, strong) SNMFakeAudioSessionManager *fakeSessionManager;
@property (nonatomic, strong) FakeSharedAVAudioSession *fakeSharedAudioSession;

@end

@implementation SystemNotificationManagerTests

- (void)setUp
{
  [super setUp];

  self.fakeAudioEngine = [[SNMFakeAudioEngine alloc] initForTesting];
  self.fakeAudioEngine.interruptionBeginAccepted = YES;
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeRunning;
  self.fakeSessionManager = [[SNMFakeAudioSessionManager alloc] initForTesting];
  [AudioSessionManager setSharedInstanceForTesting:self.fakeSessionManager];
  [AudioEngine setSharedInstanceForTesting:self.fakeAudioEngine];
  self.fakeSharedAudioSession = [[FakeSharedAVAudioSession alloc] init];
  SetFakeSharedAudioSession(self.fakeSharedAudioSession);

  self.capturedEvent = [[CapturedSystemEvent alloc] init];
  [self.capturedEvent resetCapturedEvent];

  auto eventDispatcher = std::make_shared<FakeEventDispatcher>();
  __weak CapturedSystemEvent *capturedEvent = self.capturedEvent;
  eventDispatcher->onDispatch =
      [capturedEvent](audioapi::AudioEvent eventName, audioapi::AudioEventPayload payload) {
        [capturedEvent invokeHandlerWithEventName:eventName payload:std::move(payload)];
      };
  self.manager = [[SystemNotificationManager alloc] initWithEventDispatcher:eventDispatcher];
}

- (void)tearDown
{
  [self.manager stopPollingSecondaryAudioHint];
  [self.manager cleanup];
  [self.fakeAudioEngine cleanup];
  [self.fakeSessionManager cleanup];
  [AudioEngine setSharedInstanceForTesting:nil];
  [AudioSessionManager setSharedInstanceForTesting:nil];
  self.manager = nil;
  self.capturedEvent = nil;
  self.fakeAudioEngine = nil;
  self.fakeSessionManager = nil;
  self.fakeSharedAudioSession = nil;

  ClearFakeSharedAudioSession();

  [super tearDown];
}

- (void)flushMainQueue
{
  XCTestExpectation *expectation = [self expectationWithDescription:@"Flush main queue"];
  dispatch_async(dispatch_get_main_queue(), ^{ [expectation fulfill]; });
  [self waitForExpectations:@[ expectation ] timeout:1.0];
}

- (NSNotification *)interruptionNotificationWithType:(AVAudioSessionInterruptionType)type
                                              option:(AVAudioSessionInterruptionOptions)option
{
  return [NSNotification notificationWithName:AVAudioSessionInterruptionNotification
                                       object:nil
                                     userInfo:@{
                                       AVAudioSessionInterruptionTypeKey : @(type),
                                       AVAudioSessionInterruptionOptionKey : @(option),
                                     }];
}

- (NSNotification *)secondaryAudioNotificationWithType:
    (AVAudioSessionSilenceSecondaryAudioHintType)type
{
  return [NSNotification notificationWithName:AVAudioSessionSilenceSecondaryAudioHintNotification
                                       object:nil
                                     userInfo:@{
                                       AVAudioSessionSilenceSecondaryAudioHintTypeKey : @(type),
                                     }];
}

- (NSNotification *)routeChangeNotificationWithReason:(AVAudioSessionRouteChangeReason)reason
{
  return [NSNotification notificationWithName:AVAudioSessionRouteChangeNotification
                                       object:nil
                                     userInfo:@{
                                       AVAudioSessionRouteChangeReasonKey : @(reason),
                                     }];
}

- (void)testObserveVolumeChangesIsIdempotent
{
  [self.manager observeVolumeChanges:YES];
  [self.manager observeVolumeChanges:YES];

  XCTAssertTrue(self.manager.volumeChangesObserved);
  XCTAssertEqual(self.fakeSharedAudioSession.addObserverCallCount, 1);
  XCTAssertEqualObjects(self.fakeSharedAudioSession.lastAddedKeyPath, @"outputVolume");
  XCTAssertEqual(self.fakeSharedAudioSession.lastAddedOptions, NSKeyValueObservingOptionNew);
  XCTAssertNotEqual(self.fakeSharedAudioSession.lastAddedContext, nullptr);

  [self.manager observeVolumeChanges:NO];
  [self.manager observeVolumeChanges:NO];

  XCTAssertFalse(self.manager.volumeChangesObserved);
  XCTAssertEqual(self.fakeSharedAudioSession.removeObserverCallCount, 1);
}

- (void)testObserveValueForKeyPathRequiresExpectedContextAndEnabledObservation
{
  [self.manager observeVolumeChanges:YES];

  [self.capturedEvent resetCapturedEvent];
  [self.manager observeValueForKeyPath:@"outputVolume"
                              ofObject:nil
                                change:@{@"new" : @0.25f}
                               context:nil];
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);

  [self.manager observeValueForKeyPath:@"outputVolume"
                              ofObject:nil
                                change:@{@"new" : @0.75f}
                               context:self.fakeSharedAudioSession.lastAddedContext];

  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqual(
      self.capturedEvent.lastEventNameRaw,
      static_cast<NSInteger>(audioapi::AudioEvent::VOLUME_CHANGE));
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"value"], @0.75f);
}

- (void)testActivelyReclaimSessionRegistersObserverAndStartsPolling
{
  FakeNotificationCenter *fakeNotificationCenter = [[FakeNotificationCenter alloc] init];
  self.manager.notificationCenter = (NSNotificationCenter *)fakeNotificationCenter;

  [self.manager activelyReclaimSession:YES];
  [self flushMainQueue];

  XCTAssertEqual(fakeNotificationCenter.addObserverCallCount, 1);
  XCTAssertEqualObjects(
      fakeNotificationCenter.addedNotificationNames.firstObject,
      AVAudioSessionSilenceSecondaryAudioHintNotification);
  XCTAssertNotNil(self.manager.hintPollingTimer);

  [self.manager activelyReclaimSession:NO];

  XCTAssertEqual(fakeNotificationCenter.removeObserverCallCount, 1);
  XCTAssertEqualObjects(
      fakeNotificationCenter.removedNotificationNames.firstObject,
      AVAudioSessionSilenceSecondaryAudioHintNotification);
  XCTAssertNil(self.manager.hintPollingTimer);
}

- (void)testHandleInterruptionBeganMarksInactiveAndEmitsEventWhenObserved
{
  [self.manager observeAudioInterruptions:YES];

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 1);
  XCTAssertEqual(self.fakeAudioEngine.interruptionBeginCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqual(
      self.capturedEvent.lastEventNameRaw,
      static_cast<NSInteger>(audioapi::AudioEvent::INTERRUPTION));
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"began");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @NO);
}

- (void)testCleanupDropsWorkStillQueuedOnTheMainQueue
{
  [self.manager observeAudioInterruptions:YES];
  [self.manager activelyReclaimSession:YES];
  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                                         option:0]];
  [self.manager handleEngineConfigurationChange:nil];

  [self.manager cleanup];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionBeginCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.restartAudioEngineCallCount, 0);
  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 0);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
  XCTAssertNil(self.manager.hintPollingTimer);
}

- (void)testRecordingObserverIgnoresInterruptionWithoutActiveInput
{
  [self.manager observeRecordingInterruptions:YES];

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self flushMainQueue];

  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
}

- (void)interruptRecordingThenEndWithOutcome:(AudioEngineInterruptionEndOutcome)outcome
                          pausedMeanwhile:(BOOL)pausedMeanwhile
{
  self.fakeAudioEngine.fakeIsInputActive = YES;
  self.fakeAudioEngine.interruptionEndOutcome = outcome;

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self flushMainQueue];
  self.fakeAudioEngine.fakeIsInputActive = !pausedMeanwhile;
  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                                         option:0]];
  [self flushMainQueue];
}

- (void)testObservingDuringRecordingInterruptionReportsItOnce
{
  self.fakeAudioEngine.fakeIsInputActive = YES;
  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self flushMainQueue];
  XCTAssertEqual(self.capturedEvent.interruptionBodies.count, 0);

  [self.manager observeRecordingInterruptions:YES];
  [self.manager observeRecordingInterruptions:YES];
  [self flushMainQueue];

  NSArray *expected = @[
    @{@"type" : @"began", @"shouldResume" : @NO, @"source" : @"recording"},
  ];
  XCTAssertEqualObjects(self.capturedEvent.interruptionBodies, expected);
}

- (void)testRecordingObserverReportsResumeRegardlessOfAppleHint
{
  [self.manager observeRecordingInterruptions:YES];

  [self interruptRecordingThenEndWithOutcome:AudioEngineInterruptionEndOutcomeRunning
                             pausedMeanwhile:NO];

  NSArray *expected = @[
    @{@"type" : @"began", @"shouldResume" : @NO, @"source" : @"recording"},
    @{@"type" : @"ended", @"shouldResume" : @YES, @"source" : @"recording"},
  ];
  XCTAssertEqualObjects(self.capturedEvent.interruptionBodies, expected);
}

- (void)testRecorderPausedDuringInterruptionDoesNotHearItEnd
{
  [self.manager observeRecordingInterruptions:YES];

  [self interruptRecordingThenEndWithOutcome:AudioEngineInterruptionEndOutcomePaused
                             pausedMeanwhile:YES];

  NSArray *expected = @[
    @{@"type" : @"began", @"shouldResume" : @NO, @"source" : @"recording"},
  ];
  XCTAssertEqualObjects(self.capturedEvent.interruptionBodies, expected);
}

- (void)testBothObserversReportEachInterruptionWithTheirSource
{
  [self.manager observeAudioInterruptions:YES];
  [self.manager observeRecordingInterruptions:YES];
  self.fakeAudioEngine.fakeIsInputActive = YES;
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomePaused;

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                                         option:0]];
  [self flushMainQueue];

  NSArray *expected = @[
    @{@"type" : @"began", @"shouldResume" : @NO, @"source" : @"audio"},
    @{@"type" : @"began", @"shouldResume" : @NO, @"source" : @"recording"},
    @{@"type" : @"ended", @"shouldResume" : @NO, @"source" : @"audio"},
    // The engine stayed paused with the input still active, so the recording did not come back.
    @{@"type" : @"ended", @"shouldResume" : @NO, @"source" : @"recording"},
  ];
  XCTAssertEqualObjects(self.capturedEvent.interruptionBodies, expected);
}

- (void)testHandleInterruptionBeganDoesNotEmitWhenBeginIsRejected
{
  [self.manager observeAudioInterruptions:YES];
  self.fakeAudioEngine.interruptionBeginAccepted = NO;

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 1);
  XCTAssertEqual(self.fakeAudioEngine.interruptionBeginCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
}

- (void)testHandleInterruptionEndedRecoversAndEmitsEventWhenObserved
{
  [self.manager observeAudioInterruptions:YES];

  [self.manager
      handleInterruption:
          [self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                          option:AVAudioSessionInterruptionOptionShouldResume]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertTrue(self.fakeAudioEngine.lastShouldResume);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqual(
      self.capturedEvent.lastEventNameRaw,
      static_cast<NSInteger>(audioapi::AudioEvent::INTERRUPTION));
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"ended");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @YES);
}

- (void)testHandleInterruptionEndedDoesNotEmitWhenResumeFails
{
  [self.manager observeAudioInterruptions:YES];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeStillInterrupted;

  [self.manager
      handleInterruption:
          [self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                          option:AVAudioSessionInterruptionOptionShouldResume]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
}

- (void)testHandleInterruptionEndedEmitsWhenPausedAfterPoliteNonResume
{
  [self.manager observeAudioInterruptions:YES];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomePaused;

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                                         option:0]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertFalse(self.fakeAudioEngine.lastShouldResume);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"ended");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @NO);
}

- (void)testHandleInterruptionEndedResumesEngineWhenNotObserved
{
  [self.manager
      handleInterruption:
          [self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                          option:AVAudioSessionInterruptionOptionShouldResume]];
  [self flushMainQueue];

  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertTrue(self.fakeAudioEngine.lastShouldResume);
}

- (void)prepareInterruptedRecordingEngine
{
  self.fakeAudioEngine.state = AudioEngineStateInterrupted;
  self.fakeAudioEngine.fakeHasInputRegistration = YES;
}

- (void)testForegroundRetryDoesNotResumeBeforeInterruptionEnded
{
  [self prepareInterruptedRecordingEngine];
  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self flushMainQueue];

  [self.manager handleWillEnterForeground:nil];
  [self.manager handleDidBecomeActive:nil];
  [self flushMainQueue];

  XCTAssertFalse(self.manager.interruptionEndedDelivered);
  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 0);
}

- (void)testForegroundRetryResumesAfterFailedInterruptionEnded
{
  [self prepareInterruptedRecordingEngine];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeStillInterrupted;
  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self.manager
      handleInterruption:
          [self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                          option:AVAudioSessionInterruptionOptionShouldResume]];
  [self flushMainQueue];

  NSInteger endCountAfterEnded = self.fakeAudioEngine.interruptionEndCallCount;
  XCTAssertTrue(self.manager.interruptionEndedDelivered);
  XCTAssertEqual(endCountAfterEnded, 1);
  XCTAssertEqual(self.fakeAudioEngine.state, AudioEngineStateInterrupted);

  [self.manager handleWillEnterForeground:nil];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, endCountAfterEnded + 1);
  XCTAssertTrue(self.fakeAudioEngine.lastShouldResume);
}

- (void)testForegroundRetryReplaysCapturedInterruptionShouldResumeNo
{
  [self.manager observeAudioInterruptions:YES];
  [self prepareInterruptedRecordingEngine];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeStillInterrupted;

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                                         option:0]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertFalse(self.fakeAudioEngine.lastShouldResume);
  XCTAssertEqualObjects(self.manager.interruptionShouldResume, @NO);

  [self.capturedEvent resetCapturedEvent];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeRunning;

  [self.manager handleWillEnterForeground:nil];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 2);
  XCTAssertFalse(self.fakeAudioEngine.lastShouldResume);
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"ended");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @NO);
}

- (void)testForegroundRetryEmitsEndedWhenObservedResumeSucceedsAfterFailedEnd
{
  [self.manager observeAudioInterruptions:YES];
  [self prepareInterruptedRecordingEngine];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeStillInterrupted;

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeBegan
                                                         option:0]];
  [self.manager
      handleInterruption:
          [self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                          option:AVAudioSessionInterruptionOptionShouldResume]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"began");

  [self.capturedEvent resetCapturedEvent];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeRunning;

  [self.manager handleWillEnterForeground:nil];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 2);
  XCTAssertTrue(self.fakeAudioEngine.lastShouldResume);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"ended");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @YES);
}

- (void)testForegroundRetryAfterSuccessfulResumeIsNoOp
{
  [self.manager observeAudioInterruptions:YES];
  [self prepareInterruptedRecordingEngine];

  [self.manager
      handleInterruption:
          [self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                          option:AVAudioSessionInterruptionOptionShouldResume]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"ended");

  [self.capturedEvent resetCapturedEvent];
  [self.manager handleDidBecomeActive:nil];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
}

- (void)testHandleSecondaryAudioBeginMarksInactiveAndEmitsEventWhenObserved
{
  [self.manager observeAudioInterruptions:YES];

  [self.manager handleSecondaryAudio:[self secondaryAudioNotificationWithType:
                                               AVAudioSessionSilenceSecondaryAudioHintTypeBegin]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 1);
  XCTAssertEqual(self.fakeAudioEngine.interruptionBeginCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqual(
      self.capturedEvent.lastEventNameRaw,
      static_cast<NSInteger>(audioapi::AudioEvent::INTERRUPTION));
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"began");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @NO);
}

- (void)testHandleSecondaryAudioEndResumesEngineWhenNotObserved
{
  [self.manager handleSecondaryAudio:[self secondaryAudioNotificationWithType:
                                               AVAudioSessionSilenceSecondaryAudioHintTypeEnd]];
  [self flushMainQueue];

  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertTrue(self.fakeAudioEngine.lastShouldResume);
}

- (void)testHandleSecondaryAudioEndRecoversAndEmitsEventWhenObserved
{
  [self.manager observeAudioInterruptions:YES];

  [self.manager handleSecondaryAudio:[self secondaryAudioNotificationWithType:
                                               AVAudioSessionSilenceSecondaryAudioHintTypeEnd]];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertTrue(self.fakeAudioEngine.lastShouldResume);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"ended");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @YES);
}

- (void)testHandleRouteChangeMapsReasonsAndFallsBackToUnknown
{
  NSArray<NSDictionary *> *cases = @[
    @{
      @"reason" : @(AVAudioSessionRouteChangeReasonNewDeviceAvailable),
      @"expected" : @"NewDeviceAvailable",
    },
    @{
      @"reason" : @(AVAudioSessionRouteChangeReasonOldDeviceUnavailable),
      @"expected" : @"OldDeviceUnavailable",
    },
    @{
      @"reason" : @(AVAudioSessionRouteChangeReasonRouteConfigurationChange),
      @"expected" : @"ConfigurationChange",
    },
    @{
      @"reason" : @999,
      @"expected" : @"Unknown",
    },
  ];

  for (NSDictionary *testCase in cases) {
    [self.capturedEvent resetCapturedEvent];

    [self.manager handleRouteChange:[self routeChangeNotificationWithReason:
                                              (AVAudioSessionRouteChangeReason)
                                                  [testCase[@"reason"] integerValue]]];

    XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
    XCTAssertEqual(
        self.capturedEvent.lastEventNameRaw,
        static_cast<NSInteger>(audioapi::AudioEvent::ROUTE_CHANGE));
    XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"reason"], testCase[@"expected"]);
  }
}

- (void)testHandleMediaServicesResetReactivatesSessionAndRestartsEngine
{
  // Only a session that was active gets re-activated after the reset.
  self.fakeSessionManager.isActive = true;
  [self.manager handleMediaServicesReset:nil];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 1);
  XCTAssertEqual(self.fakeSessionManager.ensureActiveCallCount, 1);
  XCTAssertTrue(self.fakeSessionManager.lastEnsureActiveForce);
  XCTAssertEqual(self.fakeAudioEngine.restartAudioEngineCallCount, 1);
}

- (void)testHandleEngineConfigurationChangeMarksInactiveAndRestartsEngine
{
  [self.manager handleEngineConfigurationChange:nil];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 1);
  XCTAssertEqual(self.fakeAudioEngine.restartAudioEngineCallCount, 1);
}

/// Forming a weak reference to a deallocating object aborts the process, so before the fix
/// this takes the whole test run down instead of failing.
- (void)testHandleEngineConfigurationChangeSurvivesAnEngineBeingDeallocated
{
  __block BOOL posted = NO;
  SystemNotificationManager *manager = self.manager;

  @autoreleasepool {
    DeallocatingAudioEngine *engine = [[DeallocatingAudioEngine alloc] init];
    engine.onDealloc = ^(__unsafe_unretained AVAudioEngine *deallocating) {
      dispatch_sync(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
        @autoreleasepool {
          [manager
              handleEngineConfigurationChange:
                  [NSNotification notificationWithName:AVAudioEngineConfigurationChangeNotification
                                                object:deallocating]];
          posted = YES;
        }
      });
    };
    engine = nil;
  }

  XCTAssertTrue(posted);
  [self flushMainQueue];
}

- (void)testCheckSecondaryAudioHintDoesNothingWhenStateIsUnchanged
{
  self.fakeSharedAudioSession.secondaryAudioShouldBeSilencedHint = NO;
  self.manager.wasOtherAudioPlaying = NO;

  [self.manager checkSecondaryAudioHint];
  [self flushMainQueue];

  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.interruptionBeginCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 0);
}

- (void)testCheckSecondaryAudioHintSilencedTransitionMarksInactiveAndEmitsEventWhenObserved
{
  [self.manager observeAudioInterruptions:YES];
  self.fakeSharedAudioSession.secondaryAudioShouldBeSilencedHint = YES;
  self.manager.wasOtherAudioPlaying = NO;

  [self.manager checkSecondaryAudioHint];
  [self flushMainQueue];

  XCTAssertTrue(self.manager.wasOtherAudioPlaying);
  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 1);
  XCTAssertEqual(self.fakeAudioEngine.interruptionBeginCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqual(
      self.capturedEvent.lastEventNameRaw,
      static_cast<NSInteger>(audioapi::AudioEvent::INTERRUPTION));
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"began");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @NO);
}

- (void)testCheckSecondaryAudioHintResumeTransitionRecoversAndEmitsEventWhenObserved
{
  [self.manager observeAudioInterruptions:YES];
  self.fakeSharedAudioSession.secondaryAudioShouldBeSilencedHint = NO;
  self.manager.wasOtherAudioPlaying = YES;

  [self.manager checkSecondaryAudioHint];
  [self flushMainQueue];

  XCTAssertFalse(self.manager.wasOtherAudioPlaying);
  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertTrue(self.fakeAudioEngine.lastShouldResume);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 1);
  XCTAssertEqual(
      self.capturedEvent.lastEventNameRaw,
      static_cast<NSInteger>(audioapi::AudioEvent::INTERRUPTION));
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"type"], @"ended");
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @YES);
}

- (void)testCheckSecondaryAudioHintResumeTransitionDoesNotEmitWhenResumeFails
{
  [self.manager observeAudioInterruptions:YES];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeStillInterrupted;
  self.fakeSharedAudioSession.secondaryAudioShouldBeSilencedHint = NO;
  self.manager.wasOtherAudioPlaying = YES;

  [self.manager checkSecondaryAudioHint];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
}

- (void)testCheckSecondaryAudioHintResumeTransitionResumesEngineWhenNotObserved
{
  self.fakeSharedAudioSession.secondaryAudioShouldBeSilencedHint = NO;
  self.manager.wasOtherAudioPlaying = YES;

  [self.manager checkSecondaryAudioHint];
  [self flushMainQueue];

  XCTAssertFalse(self.manager.wasOtherAudioPlaying);
  XCTAssertEqual(self.capturedEvent.eventInvocationCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 1);
  XCTAssertTrue(self.fakeAudioEngine.lastShouldResume);
}

- (void)testCheckSecondaryAudioHintResumeKeepsCapturedInterruptionShouldResumeNo
{
  [self.manager observeAudioInterruptions:YES];
  [self prepareInterruptedRecordingEngine];
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeStillInterrupted;

  [self.manager
      handleInterruption:[self interruptionNotificationWithType:AVAudioSessionInterruptionTypeEnded
                                                         option:0]];
  [self flushMainQueue];

  XCTAssertEqualObjects(self.manager.interruptionShouldResume, @NO);
  XCTAssertFalse(self.fakeAudioEngine.lastShouldResume);

  self.fakeSharedAudioSession.secondaryAudioShouldBeSilencedHint = NO;
  self.manager.wasOtherAudioPlaying = YES;
  self.fakeAudioEngine.interruptionEndOutcome = AudioEngineInterruptionEndOutcomeRunning;

  [self.manager checkSecondaryAudioHint];
  [self flushMainQueue];

  XCTAssertEqual(self.fakeAudioEngine.interruptionEndCallCount, 2);
  XCTAssertFalse(self.fakeAudioEngine.lastShouldResume);
  XCTAssertEqualObjects(self.manager.interruptionShouldResume, @NO);
  XCTAssertEqualObjects(self.capturedEvent.lastEventBody[@"shouldResume"], @NO);
}

@end
