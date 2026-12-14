#import <XCTest/XCTest.h>

#import "FakeAudioEventRegistry.h"

#import <audioapi/ios/AudioAPIModule.h>
#import <audioapi/ios/system/AudioEngine+Testing.h>
#import <audioapi/ios/system/AudioSessionManager+Testing.h>
#import <audioapi/ios/system/AudioSystem.h>

@class NotificationRegistry;
@class SystemNotificationManager;

@interface AudioSystem (TestingPrivate)

@property (class, nonatomic, readonly, nullable) SystemNotificationManager *systemNotifications;
@property (class, nonatomic, readonly, nullable) NotificationRegistry *notifications;

@end

@interface AudioAPIModule (TestingPrivate)

- (void)setAudioSessionActivity:(BOOL)enabled
                        resolve:(RCTPromiseResolveBlock)resolve
                         reject:(RCTPromiseRejectBlock)reject;

@end

static void AppendAudioModuleEvent(NSMutableArray<NSString *> *eventLog, NSString *event)
{
  @synchronized(eventLog) {
    [eventLog addObject:event];
  }
}

static NSArray<NSString *> *CopyAudioModuleEvents(NSMutableArray<NSString *> *eventLog)
{
  @synchronized(eventLog) {
    return [eventLog copy];
  }
}

@interface FakeAudioAPIModuleEngine : AudioEngine

@property (nonatomic, assign) NSInteger onSessionDeactivatedCallCount;
@property (nonatomic, strong) NSMutableArray<NSString *> *eventLog;

@end

@implementation FakeAudioAPIModuleEngine

- (void)createAudioEngineIfNeeded
{
  // Avoid spinning up a real AVAudioEngine for module unit tests.
}

- (void)onSessionDeactivated
{
  self.onSessionDeactivatedCallCount += 1;
  AppendAudioModuleEvent(self.eventLog, @"onSessionDeactivated");
  if (self.state != AudioEngineStateIdle) {
    self.state = AudioEngineStatePaused;
  }
}

@end

@interface FakeAudioAPIModuleSessionManager : AudioSessionManager

@property (nonatomic, assign) NSInteger setActiveCallCount;
@property (nonatomic, assign) NSInteger markInactiveCallCount;
@property (nonatomic, assign) BOOL lastSetActiveValue;
@property (nonatomic, strong) NSMutableArray<NSString *> *eventLog;
/// Runs once, after the next change of the active state.
@property (nonatomic, copy) dispatch_block_t afterSetActive;

@end

@implementation FakeAudioAPIModuleSessionManager

- (bool)setActive:(bool)active error:(NSError **)error
{
  self.setActiveCallCount += 1;
  self.lastSetActiveValue = active;
  AppendAudioModuleEvent(self.eventLog, @"setActive");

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

  dispatch_block_t afterSetActive = self.afterSetActive;
  self.afterSetActive = nil;
  if (afterSetActive != nil) {
    afterSetActive();
  }
  return true;
}

- (void)markInactive
{
  self.markInactiveCallCount += 1;
  self.isActive = false;
  AppendAudioModuleEvent(self.eventLog, @"markInactive");
}

@end

@interface AudioAPIModuleTests : XCTestCase

@property (nonatomic, strong) AudioAPIModule *module;
@property (nonatomic, strong) FakeAudioAPIModuleEngine *fakeAudioEngine;
@property (nonatomic, strong) FakeAudioAPIModuleSessionManager *fakeSessionManager;
@property (nonatomic, strong) NSMutableArray<NSString *> *eventLog;

@end

@implementation AudioAPIModuleTests

- (void)setUp
{
  [super setUp];

  self.eventLog = [[NSMutableArray alloc] init];
  self.module = [[AudioAPIModule alloc] init];
  self.fakeAudioEngine = [[FakeAudioAPIModuleEngine alloc] initForTesting];
  self.fakeAudioEngine.eventLog = self.eventLog;
  self.fakeSessionManager = [[FakeAudioAPIModuleSessionManager alloc] initForTesting];
  self.fakeSessionManager.eventLog = self.eventLog;
  [AudioSessionManager setSharedInstanceForTesting:self.fakeSessionManager];
  [AudioEngine setSharedInstanceForTesting:self.fakeAudioEngine];
}

- (void)tearDown
{
  [self.fakeAudioEngine cleanup];
  [self.fakeSessionManager cleanup];
  [AudioEngine setSharedInstanceForTesting:nil];
  [AudioSessionManager setSharedInstanceForTesting:nil];

  self.module = nil;
  self.fakeAudioEngine = nil;
  self.fakeSessionManager = nil;
  self.eventLog = nil;

  [super tearDown];
}

- (NSArray<NSString *> *)invokeSetAudioSessionActivity:(BOOL)enabled
                                      rejectionCodeOut:(NSString **)rejectionCodeOut
{
  XCTestExpectation *resolveExpectation =
      [self expectationWithDescription:@"setAudioSessionActivity"];
  __block NSArray<NSString *> *eventsAtResolve = nil;
  __block NSString *rejectionCode = nil;
  NSMutableArray<NSString *> *eventLog = self.eventLog;

  [self.module setAudioSessionActivity:enabled
      resolve:^(id result) {
        AppendAudioModuleEvent(eventLog, @"resolve");
        eventsAtResolve = CopyAudioModuleEvents(eventLog);
        XCTAssertNil(result);
        [resolveExpectation fulfill];
      }
      reject:^(NSString *code, NSString *message, NSError *error) {
        rejectionCode = code;
        [resolveExpectation fulfill];
      }];

  [self waitForExpectations:@[ resolveExpectation ] timeout:1.0];

  if (rejectionCodeOut != nil) {
    *rejectionCodeOut = rejectionCode;
  }

  return eventsAtResolve;
}

- (void)testSetAudioSessionActivityFalseWaitsForSessionDeactivationBeforeResolve
{
  self.fakeSessionManager.isActive = YES;
  self.fakeAudioEngine.state = AudioEngineStateInterrupted;

  NSString *rejectionCode = nil;
  NSArray<NSString *> *eventsAtResolve = [self invokeSetAudioSessionActivity:NO
                                                            rejectionCodeOut:&rejectionCode];

  XCTAssertNil(rejectionCode);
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

  NSString *rejectionCode = nil;
  NSArray<NSString *> *eventsAtResolve = [self invokeSetAudioSessionActivity:NO
                                                            rejectionCodeOut:&rejectionCode];

  XCTAssertNil(rejectionCode);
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

  NSString *rejectionCode = nil;
  NSArray<NSString *> *eventsAtResolve = [self invokeSetAudioSessionActivity:NO
                                                            rejectionCodeOut:&rejectionCode];

  XCTAssertNil(rejectionCode);
  XCTAssertEqual(self.fakeSessionManager.setActiveCallCount, 1);
  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.onSessionDeactivatedCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.state, AudioEngineStateInterrupted);
  XCTAssertTrue(self.fakeSessionManager.isActive);
  XCTAssertEqualObjects(eventsAtResolve, (@[ @"setActive", @"resolve" ]));
}

- (void)testDeactivationOvertakenByAReinstallLeavesTheNewInstallAlone
{
  [AudioSystem initializeWithEventRegistry:std::make_shared<FakeAudioEventRegistry>()];
  self.fakeSessionManager.isActive = YES;
  self.fakeSessionManager.afterSetActive = ^{
    [AudioSystem initializeWithEventRegistry:std::make_shared<FakeAudioEventRegistry>()];
  };

  XCTestExpectation *completed = [self expectationWithDescription:@"setSessionActivity"];
  [AudioSystem setSessionActivity:NO
                       completion:^(NSError *error) {
                         XCTAssertNil(error);
                         [completed fulfill];
                       }];
  [self waitForExpectations:@[ completed ] timeout:1.0];

  XCTAssertEqual(self.fakeSessionManager.markInactiveCallCount, 0);
  XCTAssertEqual(self.fakeAudioEngine.onSessionDeactivatedCallCount, 0);

  [AudioSystem cleanup];
}

- (void)testAudioSystemCleansUpAnInstallThatWasNeverCleanedUp
{
  [AudioSystem initializeWithEventRegistry:std::make_shared<FakeAudioEventRegistry>()];
  SystemNotificationManager *firstSystemNotifications = AudioSystem.systemNotifications;
  NotificationRegistry *firstNotifications = AudioSystem.notifications;
  XCTAssertNotNil(firstSystemNotifications);
  XCTAssertNotNil(firstNotifications);
  self.fakeSessionManager.shouldManageSession = NO;

  [AudioSystem initializeWithEventRegistry:std::make_shared<FakeAudioEventRegistry>()];
  XCTAssertTrue(self.fakeSessionManager.shouldManageSession);
  XCTAssertNotEqual(AudioSystem.systemNotifications, firstSystemNotifications);
  XCTAssertNotEqual(AudioSystem.notifications, firstNotifications);

  [AudioSystem cleanup];
  XCTAssertNil(AudioSystem.systemNotifications);
  XCTAssertNil(AudioSystem.notifications);
}

@end
