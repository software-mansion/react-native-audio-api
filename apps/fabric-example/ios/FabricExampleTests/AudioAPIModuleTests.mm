#import <XCTest/XCTest.h>

#import <audioapi/ios/AudioAPIHost.h>
#import <audioapi/ios/react-native/AudioAPIModule.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/jsi/IJsThreadInvoker.h>

#include <memory>

@interface AudioAPIModule (TestingPrivate)

- (void)setAudioSessionActivity:(BOOL)enabled
                        resolve:(RCTPromiseResolveBlock)resolve
                         reject:(RCTPromiseRejectBlock)reject;

@end

/// The tests have no JS runtime to run the work on.
class DroppingJsThreadInvoker final : public audioapi::IJsThreadInvoker {
 public:
  void invokeAsync(audioapi::JsThreadWork &&work) noexcept override {}
};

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
  self.module.host =
      [[AudioAPIHost alloc] initWithJsInvoker:std::make_shared<DroppingJsThreadInvoker>()];
  self.fakeAudioEngine = [[FakeAudioAPIModuleEngine alloc] init];
  self.fakeAudioEngine.eventLog = self.eventLog;
  self.fakeSessionManager = [[FakeAudioAPIModuleSessionManager alloc] init];
  self.fakeSessionManager.eventLog = self.eventLog;
  // Both properties are readonly; key-value coding sets their instance variables.
  [self.module.host setValue:self.fakeAudioEngine forKey:@"audioEngine"];
  [self.module.host setValue:self.fakeSessionManager forKey:@"audioSessionManager"];
}

- (void)tearDown
{
  [self.module.host cleanup];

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

@end
