#import <XCTest/XCTest.h>

#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine+Testing.h>
#import <audioapi/ios/system/AudioEngineToken.h>
#import <audioapi/ios/system/AudioSessionManager+Testing.h>

@interface AudioEngine (TestingPrivate)

- (void)createAudioEngineIfNeeded;
- (void)destroyAudioEngine;

@end

@interface FakeAudioInputNode : NSObject

@property (nonatomic, strong) AVAudioFormat *outputFormat;

- (instancetype)initWithOutputFormat:(AVAudioFormat *)outputFormat;
- (AVAudioFormat *)outputFormatForBus:(AVAudioNodeBus)bus;

@end

@implementation FakeAudioInputNode

- (instancetype)initWithOutputFormat:(AVAudioFormat *)outputFormat
{
  if (self = [super init]) {
    self.outputFormat = outputFormat;
  }

  return self;
}

- (AVAudioFormat *)outputFormatForBus:(AVAudioNodeBus)bus
{
  return self.outputFormat;
}

@end

@interface FakeAudioEngine : AVAudioEngine

@property (nonatomic, assign) BOOL fakeRunning;
@property (nonatomic, strong) NSError *startError;
/// `startAndReturnError:` may return NO without setting an error.
@property (nonatomic, assign) BOOL startFailsWithoutError;
@property (nonatomic, assign) NSInteger attachNodeCallCount;
@property (nonatomic, assign) NSInteger detachNodeCallCount;
@property (nonatomic, assign) NSInteger connectCallCount;
@property (nonatomic, assign) NSInteger prepareCallCount;
@property (nonatomic, assign) NSInteger startCallCount;
@property (nonatomic, assign) NSInteger stopCallCount;
@property (nonatomic, assign) NSInteger pauseCallCount;
@property (nonatomic, assign) NSInteger resetCallCount;
@property (nonatomic, strong) NSMutableArray<AVAudioNode *> *recordedAttachedNodes;
@property (nonatomic, strong) NSMutableArray<AVAudioNode *> *recordedDetachedNodes;
@property (nonatomic, strong) NSMutableArray<NSDictionary *> *connections;
@property (nonatomic, strong) AVAudioNode *fakeMainMixerNode;
@property (nonatomic, strong) FakeAudioInputNode *fakeInputNode;

- (instancetype)initWithInputFormat:(AVAudioFormat *)inputFormat;

@end

@implementation FakeAudioEngine

- (instancetype)init
{
  return [self initWithInputFormat:nil];
}

- (instancetype)initWithInputFormat:(AVAudioFormat *)inputFormat
{
  if (self = [super init]) {
    self.recordedAttachedNodes = [[NSMutableArray alloc] init];
    self.recordedDetachedNodes = [[NSMutableArray alloc] init];
    self.connections = [[NSMutableArray alloc] init];
    self.fakeMainMixerNode = [[AVAudioMixerNode alloc] init];
    self.fakeInputNode = [[FakeAudioInputNode alloc] initWithOutputFormat:inputFormat];
  }

  return self;
}

- (BOOL)isRunning
{
  return self.fakeRunning;
}

- (AVAudioMixerNode *)mainMixerNode
{
  return (AVAudioMixerNode *)self.fakeMainMixerNode;
}

- (AVAudioInputNode *)inputNode
{
  return (AVAudioInputNode *)self.fakeInputNode;
}

- (void)attachNode:(AVAudioNode *)node
{
  self.attachNodeCallCount += 1;
  [self.recordedAttachedNodes addObject:node];
}

- (void)detachNode:(AVAudioNode *)node
{
  self.detachNodeCallCount += 1;
  [self.recordedDetachedNodes addObject:node];
}

- (void)connect:(AVAudioNode *)node1 to:(AVAudioNode *)node2 format:(AVAudioFormat *)format
{
  self.connectCallCount += 1;
  [self.connections addObject:@{
    @"from" : node1,
    @"to" : node2,
    @"format" : format ?: [NSNull null],
  }];
}

- (void)prepare
{
  self.prepareCallCount += 1;
}

- (BOOL)startAndReturnError:(NSError **)outError
{
  self.startCallCount += 1;

  if (outError != nil) {
    *outError = self.startError;
  }

  self.fakeRunning = self.startError == nil && !self.startFailsWithoutError;
  return self.fakeRunning;
}

- (void)stop
{
  self.stopCallCount += 1;
  self.fakeRunning = NO;
}

- (void)pause
{
  self.pauseCallCount += 1;
  self.fakeRunning = NO;
}

- (void)reset
{
  self.resetCallCount += 1;
}

@end

@interface FakeAudioSessionManager : AudioSessionManager

@property (nonatomic, assign) BOOL ensureActiveResult;
@property (nonatomic, strong) NSError *ensureActiveFailure;
@property (nonatomic, assign) NSInteger ensureActiveCallCount;
@property (nonatomic, assign) NSInteger setActiveCallCount;
@property (nonatomic, assign) BOOL lastEnsureActiveForce;
@property (nonatomic, assign) BOOL lastSetActiveValue;

@end

@implementation FakeAudioSessionManager

- (instancetype)initForTesting
{
  if (self = [super initForTesting]) {
    self.ensureActiveResult = YES;
  }

  return self;
}

- (bool)ensureActive:(bool)force error:(NSError **)error
{
  self.ensureActiveCallCount += 1;
  self.lastEnsureActiveForce = force;

  if (!self.ensureActiveResult && error != nil) {
    *error = self.ensureActiveFailure;
  } else if (error != nil) {
    *error = nil;
  }

  if (self.ensureActiveResult) {
    self.isActive = true;
  }

  return self.ensureActiveResult;
}

- (bool)setActive:(bool)active error:(NSError **)error
{
  self.setActiveCallCount += 1;
  self.lastSetActiveValue = active;

  if (error != nil) {
    *error = nil;
  }

  self.isActive = active;
  return true;
}

@end

@interface TestableAudioEngine : AudioEngine

@property (nonatomic, strong) NSMutableArray<FakeAudioEngine *> *createdFakeEngines;
@property (nonatomic, strong) NSError *nextCreatedEngineStartError;
@property (nonatomic, assign) BOOL nextCreatedEngineStartFailsWithoutError;
@property (nonatomic, strong) AVAudioFormat *defaultCreatedEngineInputFormat;
@property (nonatomic, strong) AVAudioFormat *nextCreatedEngineInputFormat;

- (FakeAudioEngine *)currentFakeAudioEngine;

@end

@implementation TestableAudioEngine

- (instancetype)initForTesting
{
  if (self = [super initForTesting]) {
    if (self.createdFakeEngines == nil) {
      self.createdFakeEngines = [[NSMutableArray alloc] init];
    }
  }

  return self;
}

- (void)createAudioEngineIfNeeded
{
  if (self.audioEngine != nil) {
    return;
  }

  if (self.createdFakeEngines == nil) {
    self.createdFakeEngines = [[NSMutableArray alloc] init];
  }

  AVAudioFormat *inputFormat =
      self.nextCreatedEngineInputFormat ?: self.defaultCreatedEngineInputFormat;
  self.nextCreatedEngineInputFormat = nil;

  FakeAudioEngine *engine = [[FakeAudioEngine alloc] initWithInputFormat:inputFormat];
  engine.startError = self.nextCreatedEngineStartError;
  self.nextCreatedEngineStartError = nil;
  engine.startFailsWithoutError = self.nextCreatedEngineStartFailsWithoutError;
  self.nextCreatedEngineStartFailsWithoutError = NO;
  [self.createdFakeEngines addObject:engine];
  self.audioEngine = engine;
}

- (FakeAudioEngine *)currentFakeAudioEngine
{
  return (FakeAudioEngine *)self.audioEngine;
}

@end

@interface AudioEngineTests : XCTestCase

@property (nonatomic, strong) TestableAudioEngine *audioEngine;
@property (nonatomic, strong) FakeAudioSessionManager *sessionManager;

@end

@implementation AudioEngineTests

+ (BOOL)testInvocationsAreParallelizable
{
  return NO;
}

- (void)setUp
{
  [super setUp];

  self.audioEngine = [[TestableAudioEngine alloc] initForTesting];
  AVAudioFormat *inputFormat = [self testInputFormat];
  self.audioEngine.defaultCreatedEngineInputFormat = inputFormat;
  self.sessionManager = [[FakeAudioSessionManager alloc] initForTesting];
  self.audioEngine.sessionManager = self.sessionManager;
  [AudioSessionManager setSharedInstanceForTesting:self.sessionManager];
  [AudioEngine setSharedInstanceForTesting:self.audioEngine];
}

- (void)tearDown
{
  [self.audioEngine cleanup];
  [AudioEngine setSharedInstanceForTesting:nil];
  [AudioSessionManager setSharedInstanceForTesting:nil];
  self.audioEngine = nil;
  self.sessionManager = nil;

  [super tearDown];
}

- (AVAudioFormat *)testFormat
{
  return [[AVAudioFormat alloc] initStandardFormatWithSampleRate:44100 channels:2];
}

- (AVAudioFormat *)testInputFormat
{
  return [self testInputFormatWithSampleRate:44100 channelCount:1];
}

- (AVAudioFormat *)testInputFormatWithSampleRate:(double)sampleRate
                                    channelCount:(AVAudioChannelCount)channelCount
{
  return [[AVAudioFormat alloc] initStandardFormatWithSampleRate:sampleRate channels:channelCount];
}

- (AVAudioSourceNode *)testSourceNode
{
  return [[AVAudioSourceNode alloc] initWithRenderBlock:^OSStatus(
                                        BOOL *isSilence,
                                        const AudioTimeStamp *timestamp,
                                        AVAudioFrameCount frameCount,
                                        AudioBufferList *outputData) {
    if (isSilence != nil) {
      *isSilence = YES;
    }

    return noErr;
  }];
}

- (AVAudioSourceNodeRenderBlock)testSourceRenderBlock
{
  return ^OSStatus(
      BOOL *isSilence,
      const AudioTimeStamp *timestamp,
      AVAudioFrameCount frameCount,
      AudioBufferList *outputData) {
    if (isSilence != nil) {
      *isSilence = YES;
    }

    return noErr;
  };
}

- (AVAudioSinkNodeReceiverBlock)testInputReceiverBlock
{
  return ^OSStatus(
      const AudioTimeStamp *timestamp,
      AVAudioFrameCount frameCount,
      const AudioBufferList *inputData) { return noErr; };
}

- (NSString *)attachSourceNodeToAudioEngine
{
  return [self.audioEngine attachSourceNodeWithRenderBlock:[self testSourceRenderBlock]
                                                sampleRate:44100
                                              channelCount:2
                                    onOutputRecoveryFailed:nil];
}

- (FakeAudioEngine *)createFakeAudioEngine
{
  [self.audioEngine createAudioEngineIfNeeded];
  return self.audioEngine.currentFakeAudioEngine;
}

- (void)testCleanupDestroysInternalEngineAndResetsStateAndDeactivatesSession
{
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.graphNeedsRebuild = YES;

  [self.audioEngine cleanup];

  XCTAssertNil(self.audioEngine.audioEngine);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
  XCTAssertEqual(self.audioEngine.sourceNodes.count, 0u);
  XCTAssertEqual(self.audioEngine.sourceFormats.count, 0u);
  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
  XCTAssertFalse(self.audioEngine.sessionDeactivationInvalidatedGraph);
  XCTAssertEqual(self.sessionManager.setActiveCallCount, 1);
  XCTAssertFalse(self.sessionManager.lastSetActiveValue);
}

- (void)testGetStateAndIsEngineRunningReflectUnderlyingEngine
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];

  XCTAssertEqual([self.audioEngine getState], AudioEngineStateIdle);
  XCTAssertFalse([self.audioEngine isEngineRunning]);

  fakeEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  XCTAssertEqual([self.audioEngine getState], AudioEngineStateRunning);
  XCTAssertTrue([self.audioEngine isEngineRunning]);

  self.audioEngine.audioEngine = nil;
  XCTAssertFalse([self.audioEngine isEngineRunning]);
}

- (void)testAudioEngineIsNotCreatedUntilFirstNodeAttach
{
  XCTAssertNil(self.audioEngine.audioEngine);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 0UL);

  [self attachSourceNodeToAudioEngine];

  XCTAssertNotNil(self.audioEngine.audioEngine);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 1UL);
}

- (void)testEngineTokenIdentifiesOnlyTheEngineItIsAttachedTo
{
  AVAudioEngine *engine = [[AVAudioEngine alloc] init];
  AudioEngineToken *token = [AudioEngineToken attachToEngine:engine];

  XCTAssertNotNil(token);
  XCTAssertEqual([AudioEngineToken tokenForEngine:engine], token);
  XCTAssertNil([AudioEngineToken tokenForEngine:nil]);
  XCTAssertNil([AudioEngineToken tokenForEngine:[[AVAudioEngine alloc] init]]);
  XCTAssertNotEqual([AudioEngineToken attachToEngine:[[AVAudioEngine alloc] init]], token);
}

- (void)testIsCurrentEngineTokenMatchesOnlyTheCurrentEngine
{
  AudioEngine *audioEngine = [[AudioEngine alloc] initForTesting];
  [audioEngine createAudioEngineIfNeeded];
  AudioEngineToken *firstToken = [AudioEngineToken tokenForEngine:audioEngine.audioEngine];

  XCTAssertNotNil(firstToken);
  XCTAssertTrue([audioEngine isCurrentEngineToken:firstToken]);
  XCTAssertFalse([audioEngine isCurrentEngineToken:nil]);
  XCTAssertFalse([audioEngine
      isCurrentEngineToken:[AudioEngineToken attachToEngine:[[AVAudioEngine alloc] init]]]);

  [audioEngine destroyAudioEngine];
  XCTAssertFalse([audioEngine isCurrentEngineToken:firstToken]);

  [audioEngine createAudioEngineIfNeeded];
  AudioEngineToken *secondToken = [AudioEngineToken tokenForEngine:audioEngine.audioEngine];
  XCTAssertFalse([audioEngine isCurrentEngineToken:firstToken]);
  XCTAssertTrue([audioEngine isCurrentEngineToken:secondToken]);

  [audioEngine cleanup];
}

- (void)testAttachSourceNodeStoresAndConnectsSource
{
  NSString *sourceNodeId =
      [self.audioEngine attachSourceNodeWithRenderBlock:[self testSourceRenderBlock]
                                             sampleRate:44100
                                           channelCount:2
                                 onOutputRecoveryFailed:nil];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  AVAudioSourceNode *sourceNode = self.audioEngine.sourceNodes[sourceNodeId];
  AVAudioFormat *format = self.audioEngine.sourceFormats[sourceNodeId];

  XCTAssertNotNil(sourceNodeId);
  XCTAssertEqual(self.audioEngine.sourceNodes.count, 1UL);
  XCTAssertEqual(self.audioEngine.sourceFormats.count, 1UL);
  XCTAssertNotNil(sourceNode);
  XCTAssertNotNil(format);
  XCTAssertEqualWithAccuracy(format.sampleRate, 44100.0, 0.001);
  XCTAssertEqual(format.channelCount, 2U);
  XCTAssertEqual(fakeEngine.attachNodeCallCount, 1);
  XCTAssertEqual(fakeEngine.connectCallCount, 1);
  XCTAssertEqualObjects(fakeEngine.recordedAttachedNodes.firstObject, sourceNode);
  XCTAssertEqualObjects(fakeEngine.connections.firstObject[@"from"], sourceNode);
  XCTAssertEqualObjects(fakeEngine.connections.firstObject[@"to"], fakeEngine.mainMixerNode);
  XCTAssertEqualObjects(fakeEngine.connections.firstObject[@"format"], format);
}

- (void)testDetachSourceNodeWithUnknownIdDoesNothing
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];

  [self.audioEngine detachSourceNodeWithId:@"missing-source"];

  XCTAssertEqual(fakeEngine.detachNodeCallCount, 0);
  XCTAssertEqual(self.audioEngine.sourceNodes.count, 0UL);
  XCTAssertEqual(self.audioEngine.sourceFormats.count, 0UL);
}

- (void)testDetachSourceNodeRemovesTrackedNodeAndClearsGraphWhenEmpty
{
  NSString *sourceNodeId = [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  AVAudioSourceNode *sourceNode = self.audioEngine.sourceNodes[sourceNodeId];
  self.audioEngine.graphNeedsRebuild = YES;

  [self.audioEngine detachSourceNodeWithId:sourceNodeId];

  XCTAssertNil(self.audioEngine.sourceNodes[sourceNodeId]);
  XCTAssertNil(self.audioEngine.sourceFormats[sourceNodeId]);
  XCTAssertEqual(fakeEngine.detachNodeCallCount, 1);
  XCTAssertEqualObjects(fakeEngine.recordedDetachedNodes.firstObject, sourceNode);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
}

- (void)testDetachSourceNodeKeepsGraphNeedsRebuildWhenInputRemains
{
  NSString *sourceNodeId = [self attachSourceNodeToAudioEngine];
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];
  self.audioEngine.graphNeedsRebuild = YES;

  [self.audioEngine detachSourceNodeWithId:sourceNodeId];

  XCTAssertEqual(self.audioEngine.sourceNodes.count, 0UL);
  XCTAssertNotNil(self.audioEngine.inputNode);
  XCTAssertTrue(self.audioEngine.graphNeedsRebuild);
}

- (void)testAttachInputNodeStoresAndConnectsInput
{
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];

  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  AVAudioSinkNode *inputNode = self.audioEngine.inputNode;
  XCTAssertNotNil(inputNode);
  XCTAssertEqual(fakeEngine.attachNodeCallCount, 1);
  XCTAssertEqual(fakeEngine.connectCallCount, 1);
  XCTAssertEqualObjects(fakeEngine.recordedAttachedNodes.firstObject, inputNode);
  XCTAssertEqualObjects(fakeEngine.connections.firstObject[@"from"], fakeEngine.inputNode);
  XCTAssertEqualObjects(fakeEngine.connections.firstObject[@"to"], inputNode);
  XCTAssertEqualObjects(
      fakeEngine.connections.firstObject[@"format"], fakeEngine.fakeInputNode.outputFormat);
}

- (void)testAttachInputNodeDefersConnectionUntilLiveInputFormatIsAvailable
{
  self.audioEngine.defaultCreatedEngineInputFormat = nil;

  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];

  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertEqual(fakeEngine.attachNodeCallCount, 0);
  XCTAssertEqual(fakeEngine.connectCallCount, 0);

  AVAudioFormat *liveInputFormat = [self testInputFormat];
  fakeEngine.fakeInputNode.outputFormat = liveInputFormat;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  XCTAssertNotNil(self.audioEngine.inputNode);
  XCTAssertEqual(fakeEngine.attachNodeCallCount, 1);
  XCTAssertEqual(fakeEngine.connectCallCount, 1);
  XCTAssertEqualObjects(fakeEngine.connections.firstObject[@"format"], liveInputFormat);
}

- (void)testDetachInputNodeWithoutInputDoesNothing
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];

  [self.audioEngine detachInputNode];

  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertEqual(fakeEngine.detachNodeCallCount, 0);
}

- (void)testDetachInputNodeClearsGraphOnlyWhenNoSourcesRemain
{
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];
  self.audioEngine.graphNeedsRebuild = YES;

  [self.audioEngine detachInputNode];

  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);

  [self attachSourceNodeToAudioEngine];
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];
  self.audioEngine.graphNeedsRebuild = YES;

  [self.audioEngine detachInputNode];

  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertTrue(self.audioEngine.graphNeedsRebuild);
}

- (void)testDetachInputNodePreservesSessionDeactivationInvalidation
{
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  fakeEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine onSessionDeactivated];
  [self.audioEngine detachInputNode];

  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
  XCTAssertTrue(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testOnInterruptionBeginOnlyTransitionsFromRunning
{
  XCTAssertFalse([self.audioEngine onInterruptionBegin]);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);

  self.audioEngine.state = AudioEngineStatePaused;
  XCTAssertFalse([self.audioEngine onInterruptionBegin]);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);

  self.audioEngine.state = AudioEngineStateRunning;
  XCTAssertTrue([self.audioEngine onInterruptionBegin]);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateInterrupted);
}

- (void)testOnSessionDeactivatedNoOpsFromIdle
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];

  [self.audioEngine onSessionDeactivated];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
  XCTAssertEqual(fakeEngine.pauseCallCount, 0);
}

- (void)testOnSessionDeactivatedPausesRunningEngine
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];
  fakeEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine onSessionDeactivated];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(fakeEngine.pauseCallCount, 1);
  XCTAssertTrue(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testOnSessionDeactivatedMarksGraphForRebuildWhenNodesAreAttached
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  fakeEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine onSessionDeactivated];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(fakeEngine.pauseCallCount, 1);
  XCTAssertTrue(self.audioEngine.graphNeedsRebuild);
  XCTAssertTrue(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testOnSessionDeactivatedTransitionsToPausedWithoutPauseWhenEngineStopped
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];
  fakeEngine.fakeRunning = NO;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine onSessionDeactivated];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(fakeEngine.pauseCallCount, 0);
  XCTAssertTrue(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testOnSessionDeactivatedTransitionsInterruptedToPaused
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];
  fakeEngine.fakeRunning = NO;
  self.audioEngine.state = AudioEngineStateInterrupted;

  [self.audioEngine onSessionDeactivated];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(fakeEngine.pauseCallCount, 0);
  XCTAssertTrue(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testOnSessionDeactivatedMarksStoppedGraphForRebuildWhenNodesAreAttached
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  fakeEngine.fakeRunning = NO;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine onSessionDeactivated];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(fakeEngine.pauseCallCount, 0);
  XCTAssertTrue(self.audioEngine.graphNeedsRebuild);
  XCTAssertTrue(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testOnInterruptionEndNoOpsUnlessInterrupted
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];

  XCTAssertEqual([self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeNoOp);

  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
  XCTAssertEqual(fakeEngine.resetCallCount, 0);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 1UL);
}

- (void)testOnInterruptionEndWithoutResumeRebuildsAndPauses
{
  [self attachSourceNodeToAudioEngine];

  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  oldEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateInterrupted;

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:false], AudioEngineInterruptionEndOutcomePaused);

  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(oldEngine.stopCallCount, 1);
  XCTAssertEqual(oldEngine.resetCallCount, 1);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 2UL);
  XCTAssertNotEqual(self.audioEngine.currentFakeAudioEngine, oldEngine);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
}

- (void)testOnInterruptionEndWithResumeRestartsEngine
{
  [self attachSourceNodeToAudioEngine];

  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  oldEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateInterrupted;

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeRunning);

  FakeAudioEngine *newEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertNotEqual(newEngine, oldEngine);
  XCTAssertEqual(newEngine.prepareCallCount, 1);
  XCTAssertEqual(newEngine.startCallCount, 1);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 2UL);
}

- (void)testOnInterruptionEndWithResumeFailureStaysInterrupted
{
  [self attachSourceNodeToAudioEngine];

  self.audioEngine.state = AudioEngineStateInterrupted;
  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  oldEngine.fakeRunning = YES;
  self.audioEngine.nextCreatedEngineStartError = [NSError errorWithDomain:@"AudioEngineTests"
                                                                     code:5
                                                                 userInfo:nil];

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeStillInterrupted);

  XCTAssertEqual(self.audioEngine.state, AudioEngineStateInterrupted);
}

/// Attaches an input whose notifications are appended to the returned array as
/// `@[ @(notification), error ?: NSNull ]`.
- (NSMutableArray<NSArray *> *)attachInputRecordingNotifications
{
  NSMutableArray<NSArray *> *notifications = [NSMutableArray array];
  [self.audioEngine
      attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                voiceProcessingEnabled:NO
                   onInputNotification:^(
                       AudioEngineInputNotification notification, NSError *error) {
                     @synchronized(notifications) {
                       [notifications addObject:@[ @(notification), error ?: [NSNull null] ]];
                     }
                   }];
  return notifications;
}

- (void)assertLastNotificationIn:(NSArray<NSArray *> *)notifications
        isRecoveryFailedWithCode:(AudioAPIErrorCode)code
{
  XCTAssertGreaterThan(notifications.count, 0UL);
  NSArray *last = notifications.lastObject;
  XCTAssertEqualObjects(last[0], @(AudioEngineInputNotificationRecoveryFailed));
  NSError *error = [last[1] isKindOfClass:[NSError class]] ? last[1] : nil;
  XCTAssertEqualObjects(error.domain, AudioAPIErrorDomain);
  XCTAssertEqual(error.code, code);
}

- (void)testOnInterruptionEndTellsTheInputWhenActivationIsRefused
{
  NSMutableArray<NSArray *> *notifications = [self attachInputRecordingNotifications];
  self.audioEngine.state = AudioEngineStateInterrupted;
  self.sessionManager.ensureActiveResult = NO;
  self.sessionManager.ensureActiveFailure = [NSError errorWithDomain:NSOSStatusErrorDomain
                                                                code:560557684
                                                            userInfo:nil];

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeStillInterrupted);

  XCTAssertEqual(notifications.count, 1UL);
  [self assertLastNotificationIn:notifications
        isRecoveryFailedWithCode:AudioAPIErrorCodeSessionActivationFailed];
}

- (void)testOnInterruptionEndTellsTheInputWhenTheRestartIsRefused
{
  NSMutableArray<NSArray *> *notifications = [self attachInputRecordingNotifications];
  self.audioEngine.state = AudioEngineStateInterrupted;
  self.audioEngine.nextCreatedEngineStartError = [NSError errorWithDomain:@"AudioEngineTests"
                                                                     code:5
                                                                 userInfo:nil];

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeStillInterrupted);

  XCTAssertEqualObjects(
      notifications.firstObject[0], @(AudioEngineInputNotificationHardwareChanged));
  [self assertLastNotificationIn:notifications
        isRecoveryFailedWithCode:AudioAPIErrorCodeEngineStartFailed];
}

- (void)testRestartAudioEngineTellsTheInputWhenTheRestartIsRefused
{
  NSMutableArray<NSArray *> *notifications = [self attachInputRecordingNotifications];
  self.audioEngine.state = AudioEngineStateRunning;
  self.audioEngine.currentFakeAudioEngine.fakeRunning = YES;
  self.audioEngine.nextCreatedEngineStartError = [NSError errorWithDomain:@"AudioEngineTests"
                                                                     code:6
                                                                 userInfo:nil];

  [self.audioEngine restartAudioEngine];

  [self assertLastNotificationIn:notifications
        isRecoveryFailedWithCode:AudioAPIErrorCodeEngineStartFailed];
}

- (void)testOnInterruptionEndStaysInterruptedWhenStartFailsWithoutError
{
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStateInterrupted;
  self.audioEngine.nextCreatedEngineStartFailsWithoutError = YES;

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeStillInterrupted);

  XCTAssertEqual(self.audioEngine.currentFakeAudioEngine.startCallCount, 1);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateInterrupted);
}

- (void)testOnInterruptionEndWithFailedActivationStaysInterrupted
{
  [self attachSourceNodeToAudioEngine];

  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  oldEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateInterrupted;
  self.sessionManager.ensureActiveResult = NO;
  self.sessionManager.ensureActiveFailure = [NSError errorWithDomain:@"AudioEngineTests"
                                                                code:8
                                                            userInfo:nil];

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeStillInterrupted);

  XCTAssertEqual(self.audioEngine.state, AudioEngineStateInterrupted);
  XCTAssertEqual(oldEngine.stopCallCount, 0);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 1UL);
}

- (void)testStartIfNecessaryReturnsFalseWhenGraphEmpty
{
  XCTAssertFalse([self.audioEngine startIfNecessary:nil]);
  XCTAssertEqual(self.sessionManager.ensureActiveCallCount, 0);
}

- (void)testStartIfNecessaryReturnsTrueWhenAlreadyRunning
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];
  fakeEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  XCTAssertEqual(self.sessionManager.ensureActiveCallCount, 0);
  XCTAssertEqual(fakeEngine.startCallCount, 0);
}

- (void)testStartIfNecessaryStartsWhenGraphExists
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertEqual(self.sessionManager.ensureActiveCallCount, 1);
  XCTAssertEqual(fakeEngine.prepareCallCount, 1);
  XCTAssertEqual(fakeEngine.startCallCount, 1);
}

- (void)testStartIfNecessaryReturnsFalseWhenSessionActivationFails
{
  [self attachSourceNodeToAudioEngine];
  self.sessionManager.ensureActiveResult = NO;
  self.sessionManager.ensureActiveFailure = [NSError errorWithDomain:@"AudioEngineTests"
                                                                code:7
                                                            userInfo:nil];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;

  XCTAssertFalse([self.audioEngine startIfNecessary:nil]);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(self.sessionManager.ensureActiveCallCount, 1);
  XCTAssertEqual(fakeEngine.startCallCount, 0);
}

- (void)testStartIfNecessaryReportsTheRefusedSessionActivation
{
  [self attachSourceNodeToAudioEngine];
  NSError *activationRefused = [NSError errorWithDomain:NSOSStatusErrorDomain
                                                   code:560557684
                                               userInfo:nil];
  self.sessionManager.ensureActiveResult = NO;
  self.sessionManager.ensureActiveFailure = activationRefused;

  NSError *error = nil;
  XCTAssertFalse([self.audioEngine startIfNecessary:&error]);

  XCTAssertEqualObjects(error.domain, AudioAPIErrorDomain);
  XCTAssertEqual(error.code, AudioAPIErrorCodeSessionActivationFailed);
  XCTAssertEqualObjects(error.userInfo[NSUnderlyingErrorKey], activationRefused);
  XCTAssertEqualObjects(error.userInfo[@"meta"][@"nativeCode"], @560557684);
  XCTAssertEqualObjects(error.userInfo[@"meta"][@"nativeDomain"], NSOSStatusErrorDomain);
}

- (void)testStartIfNecessaryReportsTheRefusedEngineStart
{
  [self attachSourceNodeToAudioEngine];
  NSError *startRefused = [NSError errorWithDomain:@"AudioEngineTests" code:9 userInfo:nil];
  self.audioEngine.currentFakeAudioEngine.startError = startRefused;

  NSError *error = nil;
  XCTAssertFalse([self.audioEngine startIfNecessary:&error]);

  XCTAssertEqualObjects(error.domain, AudioAPIErrorDomain);
  XCTAssertEqual(error.code, AudioAPIErrorCodeEngineStartFailed);
  XCTAssertEqualObjects(error.userInfo[NSUnderlyingErrorKey], startRefused);
}

- (void)testStartIfNecessaryReportsAnEmptyGraph
{
  NSError *error = nil;
  XCTAssertFalse([self.audioEngine startIfNecessary:&error]);

  XCTAssertEqualObjects(error.domain, AudioAPIErrorDomain);
  XCTAssertEqual(error.code, AudioAPIErrorCodeEngineHasNoGraph);
  XCTAssertEqual(self.sessionManager.ensureActiveCallCount, 0);
}

- (void)testStartIfNecessaryRebuildsWhenInterrupted
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  oldEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateInterrupted;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);

  FakeAudioEngine *newEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertNotEqual(newEngine, oldEngine);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 2UL);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
  XCTAssertFalse(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testStartIfNecessaryRebuildsWhenGraphNeedsRebuild
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  AVAudioSourceNode *oldSourceNode = self.audioEngine.sourceNodes.allValues.firstObject;
  self.audioEngine.graphNeedsRebuild = YES;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);

  FakeAudioEngine *newEngine = self.audioEngine.currentFakeAudioEngine;
  AVAudioSourceNode *newSourceNode = self.audioEngine.sourceNodes.allValues.firstObject;
  XCTAssertNotEqual(newEngine, oldEngine);
  XCTAssertNotEqual(newSourceNode, oldSourceNode);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 2UL);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
  XCTAssertFalse(self.audioEngine.sessionDeactivationInvalidatedGraph);
  XCTAssertEqual(newEngine.prepareCallCount, 1);
  XCTAssertEqual(newEngine.startCallCount, 1);
}

- (void)testStartIfNecessaryRebuildsAfterSessionDeactivationEvenWhenTeardownClearsGraph
{
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];

  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  oldEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine onSessionDeactivated];
  [self.audioEngine detachInputNode];
  [self.audioEngine stopIfPossible];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
  XCTAssertTrue(self.audioEngine.sessionDeactivationInvalidatedGraph);

  AVAudioFormat *recoveredInputFormat = [self testInputFormatWithSampleRate:48000 channelCount:1];
  self.audioEngine.nextCreatedEngineInputFormat = recoveredInputFormat;
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];
  AVAudioSinkNode *recoveredInputNode = self.audioEngine.inputNode;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);

  FakeAudioEngine *newEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertNotEqual(newEngine, oldEngine);
  XCTAssertEqual(self.audioEngine.createdFakeEngines.count, 2UL);
  XCTAssertEqual(newEngine.connectCallCount, 1);
  XCTAssertEqualObjects(newEngine.connections.firstObject[@"from"], newEngine.inputNode);
  XCTAssertEqualObjects(newEngine.connections.firstObject[@"to"], self.audioEngine.inputNode);
  XCTAssertEqualObjects(newEngine.connections.firstObject[@"format"], recoveredInputFormat);
  XCTAssertNotEqual(self.audioEngine.inputNode, recoveredInputNode);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
  XCTAssertFalse(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testStartIfNecessaryRebuildsInputNodeWithFreshInstance
{
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];
  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  AVAudioSinkNode *oldInputNode = self.audioEngine.inputNode;
  AVAudioFormat *replacementInputFormat = [self testInputFormatWithSampleRate:48000 channelCount:1];
  self.audioEngine.nextCreatedEngineInputFormat = replacementInputFormat;
  self.audioEngine.graphNeedsRebuild = YES;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);

  FakeAudioEngine *newEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertNotEqual(newEngine, oldEngine);
  XCTAssertNotEqual(self.audioEngine.inputNode, oldInputNode);
  XCTAssertEqual(newEngine.connectCallCount, 1);
  XCTAssertEqualObjects(newEngine.connections.firstObject[@"from"], newEngine.inputNode);
  XCTAssertEqualObjects(newEngine.connections.firstObject[@"to"], self.audioEngine.inputNode);
  XCTAssertEqualObjects(newEngine.connections.firstObject[@"format"], replacementInputFormat);
}

- (void)testStartIfNecessaryReturnsFalseWhenEngineStartFails
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  fakeEngine.startError = [NSError errorWithDomain:@"AudioEngineTests" code:9 userInfo:nil];

  XCTAssertFalse([self.audioEngine startIfNecessary:nil]);
  XCTAssertEqual(fakeEngine.startCallCount, 1);
  XCTAssertNotEqual(self.audioEngine.state, AudioEngineStateRunning);
}

- (void)testStartIfNecessaryReturnsFalseWhenEngineStartFailsWithoutError
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  fakeEngine.startFailsWithoutError = YES;

  XCTAssertFalse([self.audioEngine startIfNecessary:nil]);
  XCTAssertEqual(fakeEngine.startCallCount, 1);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
}

/// Attaches an input that records each engine it hears `HardwareChanged` for
/// while that engine has not been started yet, and runs
/// @p onFirstNotification inside the first notification.
- (NSArray<FakeAudioEngine *> *)attachInputRecordingEnginesNotifiedBeforeStart:
    (void (^)(void))onFirstNotification
{
  NSMutableArray<FakeAudioEngine *> *enginesNotifiedBeforeStart = [[NSMutableArray alloc] init];
  __block NSInteger notificationCount = 0;
  __weak TestableAudioEngine *weakEngine = self.audioEngine;
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:^(
                                     __unused AudioEngineInputNotification notification,
                                     __unused NSError *error) {
                                   FakeAudioEngine *engine = weakEngine.currentFakeAudioEngine;
                                   if (engine.startCallCount == 0) {
                                     [enginesNotifiedBeforeStart addObject:engine];
                                   }

                                   notificationCount += 1;
                                   if (notificationCount == 1 && onFirstNotification != nil) {
                                     onFirstNotification();
                                   }
                                 }];
  return enginesNotifiedBeforeStart;
}

/// Attaches an input whose first notification starts @p racingOperation on another queue, as a
/// concurrent caller would, and gives it 100 ms to finish. Sets
/// @p racingFinishedDuringNotification when it got through while the notification was still
/// running, which an engine with a single owner of its operations must prevent. Wait on
/// @p group for it to finish.
- (NSArray<FakeAudioEngine *> *)attachInputRacingOperation:(void (^)(void))racingOperation
                                                     group:(dispatch_group_t)group
                          racingFinishedDuringNotification:(BOOL *)racingFinishedDuringNotification
{
  return [self attachInputRecordingEnginesNotifiedBeforeStart:^{
    dispatch_semaphore_t racingFinished = dispatch_semaphore_create(0);
    dispatch_group_async(group, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      racingOperation();
      dispatch_semaphore_signal(racingFinished);
    });
    *racingFinishedDuringNotification =
        dispatch_semaphore_wait(
            racingFinished, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)) == 0;
  }];
}

- (void)waitForRacingOperations:(dispatch_group_t)group
{
  XCTAssertEqual(dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)), 0);
}

- (void)testStartIfNecessaryNotifiesInputBeforeStartingRebuiltGraph
{
  NSArray<FakeAudioEngine *> *enginesNotifiedBeforeStart =
      [self attachInputRecordingEnginesNotifiedBeforeStart:nil];
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStatePaused;
  self.audioEngine.graphNeedsRebuild = YES;

  // A player starts the engine the recording shares.
  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);

  FakeAudioEngine *startedEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(startedEngine, self.audioEngine.createdFakeEngines.lastObject);
  XCTAssertEqual(startedEngine.startCallCount, 1);
  XCTAssertEqual(enginesNotifiedBeforeStart.lastObject, startedEngine);
}

- (void)testDetachDuringStartNotificationWaitsForTheStart
{
  XCTSkip(@"Needs single ownership of engine operations; see the iOS engine refactor.");
  __weak TestableAudioEngine *weakEngine = self.audioEngine;
  __block NSString *sourceNodeId = nil;
  dispatch_group_t racing = dispatch_group_create();
  BOOL racingFinishedDuringNotification = YES;
  // The recorder stops and the only player detaches on another thread.
  NSArray<FakeAudioEngine *> *enginesNotifiedBeforeStart = [self
            attachInputRacingOperation:^{
              [weakEngine detachInputNode];
              [weakEngine detachSourceNodeWithId:sourceNodeId];
              [weakEngine stopIfPossible];
            }
                                 group:racing
      racingFinishedDuringNotification:&racingFinishedDuringNotification];
  sourceNodeId = [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStatePaused;
  self.audioEngine.graphNeedsRebuild = YES;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  [self waitForRacingOperations:racing];

  XCTAssertFalse(racingFinishedDuringNotification);
  XCTAssertEqual(enginesNotifiedBeforeStart.firstObject.startCallCount, 1);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
}

- (void)testRestartDuringInterruptionEndNotificationWaitsForTheStart
{
  XCTSkip(@"Needs single ownership of engine operations; see the iOS engine refactor.");
  __weak TestableAudioEngine *weakEngine = self.audioEngine;
  dispatch_group_t racing = dispatch_group_create();
  BOOL racingFinishedDuringNotification = YES;
  // A media services reset restarts the engine on another thread.
  NSArray<FakeAudioEngine *> *enginesNotifiedBeforeStart = [self
            attachInputRacingOperation:^{ [weakEngine restartAudioEngine]; }
                                 group:racing
      racingFinishedDuringNotification:&racingFinishedDuringNotification];
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStateInterrupted;

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeRunning);
  [self waitForRacingOperations:racing];

  XCTAssertFalse(racingFinishedDuringNotification);
  // The restart rebuilt the running engine afterwards and notified the input again.
  XCTAssertEqual(enginesNotifiedBeforeStart.count, 2UL);
  XCTAssertEqual(enginesNotifiedBeforeStart.firstObject.startCallCount, 1);
  FakeAudioEngine *restartedEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(enginesNotifiedBeforeStart.lastObject, restartedEngine);
  XCTAssertEqual(restartedEngine.startCallCount, 1);
}

- (void)testRouteChangeDuringInterruptionEndNotificationWaitsForTheStart
{
  XCTSkip(@"Needs single ownership of engine operations; see the iOS engine refactor.");
  __weak TestableAudioEngine *weakEngine = self.audioEngine;
  dispatch_group_t racing = dispatch_group_create();
  BOOL racingFinishedDuringNotification = YES;
  NSArray<FakeAudioEngine *> *enginesNotifiedBeforeStart = [self
            attachInputRacingOperation:^{ [weakEngine onRouteChange]; }
                                 group:racing
      racingFinishedDuringNotification:&racingFinishedDuringNotification];
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStateInterrupted;

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeRunning);
  [self waitForRacingOperations:racing];

  XCTAssertFalse(racingFinishedDuringNotification);
  FakeAudioEngine *startedEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(enginesNotifiedBeforeStart.count, 1UL);
  XCTAssertEqual(enginesNotifiedBeforeStart.firstObject, startedEngine);
  XCTAssertEqual(startedEngine.startCallCount, 1);
}

- (void)testSessionReconfigurationDuringRestartNotificationWaitsForTheStart
{
  XCTSkip(@"Needs single ownership of engine operations; see the iOS engine refactor.");
  __weak TestableAudioEngine *weakEngine = self.audioEngine;
  dispatch_group_t racing = dispatch_group_create();
  BOOL racingFinishedDuringNotification = YES;
  NSArray<FakeAudioEngine *> *enginesNotifiedBeforeStart = [self
            attachInputRacingOperation:^{ [weakEngine markSessionDeactivationInvalidatedGraph]; }
                                 group:racing
      racingFinishedDuringNotification:&racingFinishedDuringNotification];
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.currentFakeAudioEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine restartAudioEngine];
  [self waitForRacingOperations:racing];

  XCTAssertFalse(racingFinishedDuringNotification);
  FakeAudioEngine *startedEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(enginesNotifiedBeforeStart.firstObject, startedEngine);
  XCTAssertTrue(startedEngine.isRunning);
  // The mark landed after the start, so the next start rebuilds.
  XCTAssertTrue(self.audioEngine.sessionDeactivationInvalidatedGraph);
}

- (void)testHardwareChangeDuringStartNotificationWaitsForTheStart
{
  XCTSkip(@"Needs single ownership of engine operations; see the iOS engine refactor.");
  __weak TestableAudioEngine *weakEngine = self.audioEngine;
  dispatch_group_t racing = dispatch_group_create();
  BOOL racingFinishedDuringNotification = YES;
  NSArray<FakeAudioEngine *> *enginesNotifiedBeforeStart = [self
            attachInputRacingOperation:^{ [weakEngine markGraphNeedsRebuild]; }
                                 group:racing
      racingFinishedDuringNotification:&racingFinishedDuringNotification];
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStatePaused;
  self.audioEngine.graphNeedsRebuild = YES;

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  [self waitForRacingOperations:racing];

  XCTAssertFalse(racingFinishedDuringNotification);
  FakeAudioEngine *startedEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(enginesNotifiedBeforeStart.firstObject, startedEngine);
  XCTAssertEqual(startedEngine.startCallCount, 1);
  // The mark landed after the start, so the next start rebuilds.
  XCTAssertTrue(self.audioEngine.graphNeedsRebuild);
}

/// Starts an engine that records and, with @p withPlayback, plays a source.
- (NSMutableArray<NSArray *> *)startRecordingWithPlayback:(BOOL)withPlayback
{
  NSMutableArray<NSArray *> *notifications = [self attachInputRecordingNotifications];

  if (withPlayback) {
    [self attachSourceNodeToAudioEngine];
  }

  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  @synchronized(notifications) {
    [notifications removeAllObjects];
  }
  return notifications;
}

- (BOOL)isSinkAttachedTo:(FakeAudioEngine *)engine
{
  for (AVAudioNode *node in engine.recordedAttachedNodes) {
    if ([node isKindOfClass:[AVAudioSinkNode class]]) {
      return YES;
    }
  }

  return NO;
}

- (void)testSuspendInputLeavesTheRunningGraphAloneWhileSourcesPlay
{
  [self startRecordingWithPlayback:YES];
  FakeAudioEngine *engine = self.audioEngine.currentFakeAudioEngine;
  AVAudioSinkNode *sink = self.audioEngine.inputNode;

  [self.audioEngine suspendInput];

  XCTAssertEqual(self.audioEngine.currentFakeAudioEngine, engine);
  XCTAssertEqual(engine.stopCallCount, 0);
  XCTAssertEqual(engine.pauseCallCount, 0);
  XCTAssertTrue(engine.isRunning);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertEqual(self.audioEngine.inputNode, sink);
  XCTAssertNil([self.audioEngine getLiveInputFormat]);
}

- (void)testLastSourceDetachingReleasesASuspendedInput
{
  NSString *sourceNodeId = [self attachSourceNodeToAudioEngine];
  [self attachInputRecordingNotifications];
  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  [self.audioEngine suspendInput];
  FakeAudioEngine *engine = self.audioEngine.currentFakeAudioEngine;

  [self.audioEngine detachSourceNodeWithId:sourceNodeId];

  FakeAudioEngine *rebuiltEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertNotEqual(rebuiltEngine, engine);
  XCTAssertEqual(rebuiltEngine.startCallCount, 0);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertFalse([self isSinkAttachedTo:rebuiltEngine]);
}

- (void)testSuspendInputWithoutSourcesLeavesEnginePaused
{
  [self startRecordingWithPlayback:NO];

  [self.audioEngine suspendInput];

  FakeAudioEngine *rebuiltEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(rebuiltEngine.startCallCount, 0);
  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertFalse([self isSinkAttachedTo:rebuiltEngine]);
}

- (void)testSuspendInputWhileInterruptedKeepsTheEngineInterrupted
{
  [self startRecordingWithPlayback:YES];
  FakeAudioEngine *interruptedEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertTrue([self.audioEngine onInterruptionBegin]);

  [self.audioEngine suspendInput];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStateInterrupted);
  XCTAssertEqual(self.audioEngine.currentFakeAudioEngine, interruptedEngine);
}

- (void)testPlaybackStartedDuringSuspendedInputLeavesTheMicrophoneOut
{
  [self startRecordingWithPlayback:NO];
  [self.audioEngine suspendInput];

  // A player starts the way IOSAudioPlayer does.
  [self attachSourceNodeToAudioEngine];
  [self.audioEngine stopIfNecessary];
  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);

  FakeAudioEngine *playbackEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertFalse([self isSinkAttachedTo:playbackEngine]);
}

- (void)testSuspendedInputHearsNoNotificationsAndReportsNoFormat
{
  NSMutableArray<NSArray *> *notifications = [self startRecordingWithPlayback:YES];
  [self.audioEngine suspendInput];

  [self.audioEngine restartAudioEngine];

  XCTAssertEqual(notifications.count, 0UL);
  XCTAssertNil([self.audioEngine getLiveInputFormat]);
  XCTAssertNil(self.audioEngine.inputNode);
}

- (void)testResumeInputReusesASinkStillInTheRunningGraph
{
  NSMutableArray<NSArray *> *notifications = [self startRecordingWithPlayback:YES];
  [self.audioEngine suspendInput];
  FakeAudioEngine *engine = self.audioEngine.currentFakeAudioEngine;
  AVAudioSinkNode *sink = self.audioEngine.inputNode;

  XCTAssertTrue([self.audioEngine resumeInput:nil]);

  XCTAssertEqual(self.audioEngine.currentFakeAudioEngine, engine);
  XCTAssertEqual(engine.stopCallCount, 0);
  XCTAssertEqual(engine.startCallCount, 1);
  XCTAssertEqual(self.audioEngine.inputNode, sink);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertNotNil([self.audioEngine getLiveInputFormat]);
  XCTAssertEqual(notifications.count, 0UL);
}

/// The recorder resumes the input while it holds its control mutex, which the notification handler
/// takes, so the rebuild is not announced: the input reads the new format once this returns.
- (void)testResumeInputRebuildsWithTheInputWithoutNotifyingIt
{
  NSMutableArray<NSArray *> *notifications = [self startRecordingWithPlayback:NO];
  [self.audioEngine suspendInput];
  FakeAudioEngine *pausedEngine = self.audioEngine.currentFakeAudioEngine;

  XCTAssertTrue([self.audioEngine resumeInput:nil]);

  FakeAudioEngine *recordingEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertNotEqual(recordingEngine, pausedEngine);
  XCTAssertEqual(recordingEngine.startCallCount, 1);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertNotNil(self.audioEngine.inputNode);
  XCTAssertTrue([self isSinkAttachedTo:recordingEngine]);
  XCTAssertEqual(notifications.count, 0UL);
}

- (void)testResumeInputFailureTellsPlayingSources
{
  [self attachInputRecordingNotifications];
  XCTestExpectation *outputRecoveryFailed =
      [self expectationWithDescription:@"onOutputRecoveryFailed"];
  [self.audioEngine attachSourceNodeWithRenderBlock:[self testSourceRenderBlock]
                                         sampleRate:44100
                                       channelCount:2
                             onOutputRecoveryFailed:^{ [outputRecoveryFailed fulfill]; }];
  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  [self.audioEngine suspendInput];
  // A route change rebuilds the playback without the suspended input, so resuming must rebuild.
  [self.audioEngine restartAudioEngine];
  self.audioEngine.nextCreatedEngineStartError = [NSError errorWithDomain:@"AudioEngineTests"
                                                                     code:9
                                                                 userInfo:nil];

  NSError *error = nil;
  XCTAssertFalse([self.audioEngine resumeInput:&error]);

  XCTAssertEqualObjects(error.domain, AudioAPIErrorDomain);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  [self waitForExpectations:@[ outputRecoveryFailed ] timeout:1];
}

- (void)testInterruptionEndResumesPlaybackOnlyForSuspendedInput
{
  [self startRecordingWithPlayback:YES];
  [self.audioEngine suspendInput];
  XCTAssertTrue([self.audioEngine onInterruptionBegin]);

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeRunning);

  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertNil(self.audioEngine.inputNode);
  XCTAssertFalse([self isSinkAttachedTo:self.audioEngine.currentFakeAudioEngine]);
}

- (void)testInterruptionEndWithoutPlaybackResumeKeepsSuspendedInputPaused
{
  [self startRecordingWithPlayback:YES];
  [self.audioEngine suspendInput];
  XCTAssertTrue([self.audioEngine onInterruptionBegin]);

  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:false], AudioEngineInterruptionEndOutcomePaused);

  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertNil(self.audioEngine.inputNode);
}

- (void)testStopIfNecessaryNoOpsFromIdle
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];

  [self.audioEngine stopIfNecessary];

  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
  XCTAssertEqual(fakeEngine.stopCallCount, 0);
  XCTAssertNotNil(self.audioEngine.audioEngine);
}

// A recorder started during a call, the way IOSRecorderInput::open does.
- (void)testRefusedRecordingStartDuringInterruptionLeavesPlaybackToResume
{
  [self attachSourceNodeToAudioEngine];
  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
  XCTAssertTrue([self.audioEngine onInterruptionBegin]);

  self.sessionManager.ensureActiveResult = NO;
  [self.audioEngine stopIfNecessary];
  [self attachInputRecordingNotifications];
  XCTAssertFalse([self.audioEngine startInputIfNecessary:nil]);
  [self.audioEngine detachInputNode];
  [self.audioEngine stopIfPossible];
  [self.audioEngine restartAudioEngine];
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateInterrupted);

  self.sessionManager.ensureActiveResult = YES;
  XCTAssertEqual(
      [self.audioEngine onInterruptionEnd:true], AudioEngineInterruptionEndOutcomeRunning);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
}

- (void)testStopIfNecessaryStopsButPreservesEngineInstance
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;
  fakeEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine stopIfNecessary];

  XCTAssertEqual(self.audioEngine.audioEngine, fakeEngine);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
  XCTAssertEqual(fakeEngine.stopCallCount, 1);
  XCTAssertEqual(fakeEngine.resetCallCount, 0);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
}

- (void)testStopIfPossibleNoOpsWhenGraphStillExists
{
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStateRunning;
  FakeAudioEngine *fakeEngine = self.audioEngine.currentFakeAudioEngine;

  [self.audioEngine stopIfPossible];

  XCTAssertEqual(self.audioEngine.audioEngine, fakeEngine);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertEqual(fakeEngine.stopCallCount, 0);
}

- (void)testStopIfPossibleKeepsIdleGraphlessEngineAlive
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];

  [self.audioEngine stopIfPossible];

  XCTAssertEqual(self.audioEngine.audioEngine, fakeEngine);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
  XCTAssertEqual(fakeEngine.stopCallCount, 0);
  XCTAssertEqual(fakeEngine.resetCallCount, 0);
}

- (void)testStopIfPossibleStopsNonIdleGraphlessEngineWithoutDestroyingIt
{
  FakeAudioEngine *fakeEngine = [self createFakeAudioEngine];
  fakeEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine stopIfPossible];

  XCTAssertEqual(self.audioEngine.audioEngine, fakeEngine);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateIdle);
  XCTAssertEqual(fakeEngine.stopCallCount, 1);
  XCTAssertEqual(fakeEngine.resetCallCount, 0);
}

- (void)testRestartAudioEngineRebuildsWithoutRestartWhenStateIsNotRunning
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  self.audioEngine.state = AudioEngineStatePaused;

  [self.audioEngine restartAudioEngine];

  FakeAudioEngine *newEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertNotEqual(newEngine, oldEngine);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStatePaused);
  XCTAssertEqual(newEngine.startCallCount, 0);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
}

- (void)testRestartAudioEngineStopsAndRestartsWhenStateRunning
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  oldEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;

  [self.audioEngine restartAudioEngine];

  FakeAudioEngine *newEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertNotEqual(newEngine, oldEngine);
  XCTAssertEqual(oldEngine.stopCallCount, 1);
  XCTAssertEqual(newEngine.prepareCallCount, 1);
  XCTAssertEqual(newEngine.startCallCount, 1);
  XCTAssertEqual(self.sessionManager.ensureActiveCallCount, 1);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
}

- (void)testRestartAudioEngineDoesNotRecurseWhenSessionDeactivationInvalidatedGraphSet
{
  [self attachSourceNodeToAudioEngine];
  FakeAudioEngine *oldEngine = self.audioEngine.currentFakeAudioEngine;
  oldEngine.fakeRunning = YES;
  self.audioEngine.state = AudioEngineStateRunning;
  self.audioEngine.sessionDeactivationInvalidatedGraph = YES;

  [self.audioEngine restartAudioEngine];

  FakeAudioEngine *newEngine = self.audioEngine.currentFakeAudioEngine;
  XCTAssertNotEqual(newEngine, oldEngine);
  XCTAssertEqual(oldEngine.stopCallCount, 1);
  XCTAssertEqual(newEngine.prepareCallCount, 1);
  XCTAssertEqual(newEngine.startCallCount, 1);
  XCTAssertEqual(self.audioEngine.state, AudioEngineStateRunning);
  XCTAssertFalse(self.audioEngine.sessionDeactivationInvalidatedGraph);
  XCTAssertFalse(self.audioEngine.graphNeedsRebuild);
}

- (void)testConfigurationChangeCallbackCanReadLiveInputFormatWhileRestartHoldsLock
{
  __block BOOL callbackRan = NO;
  __block AVAudioFormat *formatSeenDuringRebuild = nil;

  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:^(
                                     __unused AudioEngineInputNotification notification,
                                     __unused NSError *error) {
                                   callbackRan = YES;
                                   formatSeenDuringRebuild = [self.audioEngine getLiveInputFormat];
                                 }];

  self.audioEngine.state = AudioEngineStateRunning;
  self.audioEngine.currentFakeAudioEngine.fakeRunning = YES;

  XCTestExpectation *restartFinished =
      [self expectationWithDescription:@"restartAudioEngine returned"];

  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    [self.audioEngine restartAudioEngine];
    [restartFinished fulfill];
  });

  [self waitForExpectations:@[ restartFinished ] timeout:5.0];

  XCTAssertTrue(callbackRan);
  XCTAssertNotNil(formatSeenDuringRebuild);
}

- (void)testConcurrentStartIfNecessaryDoesNotCrash
{
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStateIdle;

  dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
  dispatch_group_t group = dispatch_group_create();

  for (NSInteger index = 0; index < 20; index += 1) {
    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      [self.audioEngine startIfNecessary:nil];
      dispatch_group_leave(group);
    });
  }

  dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
  XCTAssertTrue([self.audioEngine startIfNecessary:nil]);
}

- (void)testConcurrentAttachDetachAndRestartDoesNotCrash
{
  dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
  dispatch_group_t group = dispatch_group_create();

  for (NSInteger index = 0; index < 10; index += 1) {
    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      NSString *sourceNodeId = [self attachSourceNodeToAudioEngine];
      [self.audioEngine detachSourceNodeWithId:sourceNodeId];
      dispatch_group_leave(group);
    });
  }

  for (NSInteger index = 0; index < 5; index += 1) {
    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      [self.audioEngine restartAudioEngine];
      dispatch_group_leave(group);
    });
  }

  dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
}

- (void)testConcurrentRecordAndPlayPathsDoNotCrash
{
  [self attachSourceNodeToAudioEngine];

  dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
  dispatch_group_t group = dispatch_group_create();

  for (NSInteger index = 0; index < 10; index += 1) {
    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                                  voiceProcessingEnabled:NO
                                     onInputNotification:nil];
      [self.audioEngine startIfNecessary:nil];
      dispatch_group_leave(group);
    });

    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      [self attachSourceNodeToAudioEngine];
      [self.audioEngine startIfNecessary:nil];
      dispatch_group_leave(group);
    });
  }

  dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
}

- (void)testConcurrentInterruptionAndStartDoesNotCrash
{
  [self attachSourceNodeToAudioEngine];
  self.audioEngine.state = AudioEngineStateRunning;
  self.audioEngine.currentFakeAudioEngine.fakeRunning = YES;

  dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
  dispatch_group_t group = dispatch_group_create();

  for (NSInteger index = 0; index < 10; index += 1) {
    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      [self.audioEngine onInterruptionBegin];
      [self.audioEngine onInterruptionEnd:true];
      dispatch_group_leave(group);
    });

    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      [self.audioEngine startIfNecessary:nil];
      dispatch_group_leave(group);
    });
  }

  dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
}

- (void)testConcurrentLiveInputFormatReadAndRestartDoesNotCrash
{
  [self.audioEngine attachInputNodeWithReceiverBlock:[self testInputReceiverBlock]
                              voiceProcessingEnabled:NO
                                 onInputNotification:nil];
  self.audioEngine.state = AudioEngineStateRunning;
  self.audioEngine.currentFakeAudioEngine.fakeRunning = YES;

  dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
  dispatch_group_t group = dispatch_group_create();

  for (NSInteger index = 0; index < 50; index += 1) {
    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      [self.audioEngine getLiveInputFormat];
      dispatch_group_leave(group);
    });

    dispatch_group_enter(group);
    dispatch_async(queue, ^{
      [self.audioEngine restartAudioEngine];
      dispatch_group_leave(group);
    });
  }

  dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC));
}

@end
