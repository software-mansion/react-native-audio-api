#import <XCTest/XCTest.h>

#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/IOSAudioSystem.h>

#include <audioapi/system/AudioClients.h>

#include <memory>

static void AppendAudioSystemEvent(NSMutableArray<NSString *> *eventLog, NSString *event)
{
  @synchronized(eventLog) {
    [eventLog addObject:event];
  }
}

static NSArray<NSString *> *CopyAudioSystemEvents(NSMutableArray<NSString *> *eventLog)
{
  @synchronized(eventLog) {
    return [eventLog copy];
  }
}

@interface FakeAudioSystemEngine : AudioEngine

@property (nonatomic, assign) NSInteger onSessionDeactivatedCallCount;
@property (nonatomic, strong) NSMutableArray<NSString *> *eventLog;

@end

@implementation FakeAudioSystemEngine

- (void)createAudioEngineIfNeeded
{
  // Avoid spinning up a real AVAudioEngine for audio system unit tests.
}

- (void)onSessionDeactivated
{
  self.onSessionDeactivatedCallCount += 1;
  AppendAudioSystemEvent(self.eventLog, @"onSessionDeactivated");
  if (self.state != AudioEngineStateIdle) {
    self.state = AudioEngineStatePaused;
  }
}

@end

@interface FakeAudioSystemSessionManager : AudioSessionManager

@property (nonatomic, assign) NSInteger setActiveCallCount;
@property (nonatomic, assign) NSInteger markInactiveCallCount;
@property (nonatomic, assign) BOOL lastSetActiveValue;
@property (nonatomic, strong) NSMutableArray<NSString *> *eventLog;

@end

@implementation FakeAudioSystemSessionManager

- (bool)setActive:(bool)active error:(NSError **)error
{
  self.setActiveCallCount += 1;
  self.lastSetActiveValue = active;
  AppendAudioSystemEvent(self.eventLog, @"setActive");

  if (error != nil) {
    *error = nil;
  }

  if (!self.shouldManageSession) {
    return true;
  }

  if (!active && !self.isActive) {
    return true;
  }

  self.isActive = active;
  return true;
}

- (void)markInactive
{
  self.markInactiveCallCount += 1;
  self.isActive = false;
  AppendAudioSystemEvent(self.eventLog, @"markInactive");
}

@end

@interface IOSAudioSystemTests : XCTestCase

@property (nonatomic, strong) FakeAudioSystemEngine *fakeAudioEngine;
@property (nonatomic, strong) FakeAudioSystemSessionManager *fakeSessionManager;
@property (nonatomic, strong) NSMutableArray<NSString *> *eventLog;

/// The shared instances before `setUp` replaced them, put back in `tearDown`.
@property (nonatomic, strong) AudioEngine *savedAudioEngine;
@property (nonatomic, strong) AudioSessionManager *savedSessionManager;
@end

@implementation IOSAudioSystemTests {
  /// Kept until `tearDown`: dropping it cleans the fakes up, which would add calls the tests count.
  std::unique_ptr<audioapi::IOSAudioSystem> _audioSystem;
}

- (void)setUp
{
  [super setUp];

  self.eventLog = [[NSMutableArray alloc] init];
  self.fakeAudioEngine = [[FakeAudioSystemEngine alloc] init];
  self.fakeAudioEngine.eventLog = self.eventLog;
  self.fakeSessionManager = [[FakeAudioSystemSessionManager alloc] init];
  self.fakeSessionManager.eventLog = self.eventLog;
  self.fakeAudioEngine.sessionManager = self.fakeSessionManager;
  self.savedAudioEngine = [AudioEngine sharedInstance];
  self.savedSessionManager = [AudioSessionManager sharedInstance];
  [AudioEngine setSharedInstanceForTesting:self.fakeAudioEngine];
  [AudioSessionManager setSharedInstanceForTesting:self.fakeSessionManager];
  // A lease of its own, so the test leaves `AudioClients::shared()` alone.
  _audioSystem = std::make_unique<audioapi::IOSAudioSystem>(
      std::make_shared<audioapi::AudioClients>([] {})->attach(nullptr));
}

- (void)tearDown
{
  _audioSystem.reset();
  [self.fakeAudioEngine cleanup];
  [self.fakeSessionManager cleanup];
  [AudioEngine setSharedInstanceForTesting:self.savedAudioEngine];
  [AudioSessionManager setSharedInstanceForTesting:self.savedSessionManager];

  self.fakeAudioEngine = nil;
  self.fakeSessionManager = nil;
  self.eventLog = nil;

  [super tearDown];
}

/// @returns the events up to the call's return, which `@"resolve"` closes; nil when it failed.
- (NSArray<NSString *> *)invokeSetAudioSessionActivity:(BOOL)enabled
                                            failureOut:(NSString **)failureOut
{
  auto result = _audioSystem->setAudioSessionActivity(enabled);

  if (result.is_err()) {
    if (failureOut != nil) {
      *failureOut = @(std::move(result).unwrap_err().message.c_str());
    }
    return nil;
  }

  AppendAudioSystemEvent(self.eventLog, @"resolve");
  return CopyAudioSystemEvents(self.eventLog);
}

- (void)testSetAudioSessionActivityFalseWaitsForSessionDeactivationBeforeResolve
{
  self.fakeSessionManager.isActive = YES;
  self.fakeAudioEngine.state = AudioEngineStateInterrupted;

  NSString *failure = nil;
  NSArray<NSString *> *eventsAtResolve = [self invokeSetAudioSessionActivity:NO
                                                                  failureOut:&failure];

  XCTAssertNil(failure);
  XCTAssertEqual(self.fakeSessionManager.setActiveCallCount, 1);
  XCTAssertFalse(self.fakeSessionManager.lastSetActiveValue);
  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 1);
  XCTAssertEqual(self.fakeAudioEngine.onSessionDeactivatedCallCount, 1);
  XCTAssertEqual(self.fakeAudioEngine.state, AudioEngineStatePaused);
  XCTAssertFalse(self.fakeSessionManager.isActive);
  XCTAssertEqualObjects(
      eventsAtResolve, (@[ @"setActive", @"markInactive", @"onSessionDeactivated", @"resolve" ]));
}

- (void)testSetAudioSessionActivityFalseDoesNotPauseWhenAlreadyInactive
{
  self.fakeSessionManager.isActive = NO;
  self.fakeAudioEngine.state = AudioEngineStateInterrupted;

  NSString *failure = nil;
  NSArray<NSString *> *eventsAtResolve = [self invokeSetAudioSessionActivity:NO
                                                                  failureOut:&failure];

  XCTAssertNil(failure);
  XCTAssertEqual(self.fakeSessionManager.setActiveCallCount, 1);
  XCTAssertFalse(self.fakeSessionManager.lastSetActiveValue);
  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.onSessionDeactivatedCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.state, AudioEngineStateInterrupted);
  XCTAssertFalse(self.fakeSessionManager.isActive);
  XCTAssertEqualObjects(eventsAtResolve, (@[ @"setActive", @"resolve" ]));
}

- (void)testSetAudioSessionActivityFalseDoesNotPauseWhenNotManagingSession
{
  self.fakeSessionManager.shouldManageSession = NO;
  self.fakeSessionManager.isActive = YES;
  self.fakeAudioEngine.state = AudioEngineStateInterrupted;

  NSString *failure = nil;
  NSArray<NSString *> *eventsAtResolve = [self invokeSetAudioSessionActivity:NO
                                                                  failureOut:&failure];

  XCTAssertNil(failure);
  XCTAssertEqual(self.fakeSessionManager.setActiveCallCount, 1);
  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.onSessionDeactivatedCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.state, AudioEngineStateInterrupted);
  XCTAssertTrue(self.fakeSessionManager.isActive);
  XCTAssertEqualObjects(eventsAtResolve, (@[ @"setActive", @"resolve" ]));
}

@end
