#import <XCTest/XCTest.h>

#import "FakeEventDispatcher.h"

#import <audioapi/core/inputs/AudioRecorder.h>
#import <audioapi/core/inputs/IRecorderInput.h>
#import <audioapi/core/inputs/RecordingSessionManager.h>
#import <audioapi/ios/AudioAPIModule.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine+Testing.h>
#import <audioapi/ios/system/AudioSessionManager+Testing.h>
#import <audioapi/ios/system/AudioSystem.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>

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

/// An input that captures nothing and lets a test act while its recorder is being stopped.
class FakeStoppingInput final : public audioapi::IRecorderInput {
 public:
  using Status = audioapi::Result<audioapi::NoneType, std::string>;

  /// Runs once, inside the next close().
  std::function<void()> duringClose;

  Status open(
      audioapi::RouteLease /*route*/,
      audioapi::InputOpenPurpose /*purpose*/,
      std::shared_ptr<audioapi::RecorderInputGate> /*gate*/,
      audioapi::RecorderInputEvents /*events*/) override
  {
    return Status::Ok(audioapi::None);
  }
  Status start() override
  {
    return Status::Ok(audioapi::None);
  }
  void pause() override {}
  Status resume() override
  {
    return Status::Ok(audioapi::None);
  }
  void close() override
  {
    if (auto hook = std::exchange(duringClose, nullptr)) {
      hook();
    }
  }
  [[nodiscard]] audioapi::Result<audioapi::StreamFormat, std::string> getCurrentFormat()
      const override
  {
    return audioapi::Result<audioapi::StreamFormat, std::string>::Ok(
        audioapi::StreamFormat{
            .layout = {.sampleRate = 48000.0F, .channelCount = 1},
            .maxFramesPerBuffer = 256,
        });
  }
  [[nodiscard]] bool isRunning() const override
  {
    return true;
  }
  [[nodiscard]] double latency(double callbackSeconds) const override
  {
    return callbackSeconds;
  }
};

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
/// Returned after the state has changed, as a busy deactivation does.
@property (nonatomic, strong) NSError *setActiveFailure;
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

  if (error != nil) {
    *error = self.setActiveFailure;
  }
  return self.setActiveFailure == nil;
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

- (void)testSetAudioSessionActivityFalseTellsTheEngineWhenDeactivationFailsAsBusy
{
  self.fakeSessionManager.isActive = YES;
  self.fakeSessionManager.setActiveFailure =
      [NSError errorWithDomain:NSOSStatusErrorDomain code:AVAudioSessionErrorCodeIsBusy userInfo:nil];

  NSString *rejectionCode = nil;
  [self invokeSetAudioSessionActivity:NO rejectionCodeOut:&rejectionCode];

  XCTAssertNotNil(rejectionCode);
  XCTAssertEqual(self.fakeAudioEngine.onSessionDeactivatedCallCount, 1);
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

/// A reinstall waits for a session call in progress, so it can't run inside one. On the main queue
/// it lands right after `setActive`, ahead of the main-queue work of the same call.
- (void)reinstallDuringNextSetActive
{
  self.fakeSessionManager.afterSetActive = ^{
    dispatch_async(dispatch_get_main_queue(), ^{
      [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
    });
  };
}

- (void)testDeactivationOvertakenByAReinstallLeavesTheNewInstallAlone
{
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  self.fakeSessionManager.isActive = YES;
  [self reinstallDuringNextSetActive];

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

- (void)testSessionActivityCallsAreAppliedInOrder
{
  self.fakeSessionManager.isActive = YES;
  NSMutableArray<NSString *> *eventLog = self.eventLog;
  // Gives the second call time to overtake the first.
  self.fakeSessionManager.afterSetActive = ^{
    [NSThread sleepForTimeInterval:0.1];
    AppendAudioModuleEvent(eventLog, @"deactivated");
  };

  [AudioSystem setSessionActivity:NO completion:^(NSError *error){}];
  XCTestExpectation *completed = [self expectationWithDescription:@"setSessionActivity"];
  [AudioSystem setSessionActivity:YES
                       completion:^(NSError *error) {
                         XCTAssertNil(error);
                         [completed fulfill];
                       }];
  [self waitForExpectations:@[ completed ] timeout:1.0];

  XCTAssertTrue(self.fakeSessionManager.isActive);
  XCTAssertEqualObjects(
      CopyAudioModuleEvents(eventLog),
      (@[ @"setActive", @"deactivated", @"markInactive", @"onSessionDeactivated", @"setActive" ]));
}

- (void)testCallsQueuedBeforeAReinstallAreDropped
{
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  self.fakeSessionManager.isActive = YES;
  [self reinstallDuringNextSetActive];

  [AudioSystem setSessionActivity:NO completion:^(NSError *error){}];
  XCTestExpectation *activated = [self expectationWithDescription:@"setSessionActivity"];
  [AudioSystem setSessionActivity:YES
                       completion:^(NSError *error) {
                         XCTAssertEqual(error.code, AudioAPIErrorCodeSessionActivityChangeFailed);
                         [activated fulfill];
                       }];
  XCTestExpectation *inputSet = [self expectationWithDescription:@"setInputDevice"];
  [AudioSystem setInputDevice:nil
                   completion:^(NSError *error) {
                     XCTAssertEqual(error.code, AudioAPIErrorCodePreferredInputRejected);
                     [inputSet fulfill];
                   }];
  [self waitForExpectations:@[ activated, inputSet ] timeout:1.0];

  XCTAssertFalse(self.fakeSessionManager.isActive);

  [AudioSystem cleanup];
}

/// Holds back the calls made after it until the returned semaphore is signalled.
- (dispatch_semaphore_t)holdSessionCalls
{
  dispatch_semaphore_t release = dispatch_semaphore_create(0);
  [AudioSystem getDevicesInfo:^(NSDictionary *devicesInfo) {
    dispatch_semaphore_wait(release, DISPATCH_TIME_FOREVER);
  }];
  return release;
}

- (void)testCallQueuedBeforeCleanupIsDropped
{
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  dispatch_semaphore_t release = [self holdSessionCalls];

  XCTestExpectation *dropped = [self expectationWithDescription:@"activation"];
  [AudioSystem setSessionActivity:YES
                       completion:^(NSError *error) {
                         XCTAssertEqual(error.code, AudioAPIErrorCodeSessionActivityChangeFailed);
                         [dropped fulfill];
                       }];
  [AudioSystem cleanup];
  dispatch_semaphore_signal(release);
  [self waitForExpectations:@[ dropped ] timeout:1.0];

  XCTAssertFalse(self.fakeSessionManager.isActive);
}

- (void)testReinstallDropsOnlyTheCallsOfThePreviousInstall
{
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  dispatch_semaphore_t release = [self holdSessionCalls];

  XCTestExpectation *dropped = [self expectationWithDescription:@"previous install"];
  [AudioSystem setSessionActivity:NO
                       completion:^(NSError *error) {
                         XCTAssertEqual(error.code, AudioAPIErrorCodeSessionActivityChangeFailed);
                         [dropped fulfill];
                       }];
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  self.fakeSessionManager.isActive = YES;
  const NSInteger setActiveCallCount = self.fakeSessionManager.setActiveCallCount;

  XCTestExpectation *applied = [self expectationWithDescription:@"live install"];
  [AudioSystem setSessionActivity:NO
                       completion:^(NSError *error) {
                         XCTAssertNil(error);
                         [applied fulfill];
                       }];
  dispatch_semaphore_signal(release);
  [self waitForExpectations:@[ dropped, applied ] timeout:1.0 enforceOrder:YES];

  XCTAssertEqual(self.fakeSessionManager.setActiveCallCount, setActiveCallCount + 1);
  XCTAssertEqual(self.fakeAudioEngine.onSessionDeactivatedCallCount, 1);

  [AudioSystem cleanup];
}

- (void)testCallMadeBetweenInstallsIsNotAppliedToTheNextOne
{
  [AudioSystem cleanup];
  dispatch_semaphore_t release = [self holdSessionCalls];

  XCTestExpectation *dropped = [self expectationWithDescription:@"activation"];
  [AudioSystem setSessionActivity:YES
                       completion:^(NSError *error) {
                         XCTAssertEqual(error.code, AudioAPIErrorCodeSessionActivityChangeFailed);
                         [dropped fulfill];
                       }];
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  dispatch_semaphore_signal(release);
  [self waitForExpectations:@[ dropped ] timeout:1.0];

  XCTAssertFalse(self.fakeSessionManager.isActive);

  [AudioSystem cleanup];
}

- (void)testDeactivationIsDroppedWhenAReinstallOvertakesItsRecorderStop
{
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  NotificationRegistry *firstNotifications = AudioSystem.notifications;
  auto input = std::make_shared<FakeStoppingInput>();
  auto recorder = std::make_shared<audioapi::AudioRecorder>(
      nullptr, input, audioapi::RecordingSessionManager::global());
  XCTAssertTrue(recorder->start().is_ok());

  // Keeps the stop going until the reinstall below has begun. The reinstall waits for this stop in
  // turn, so it cannot finish unseen.
  dispatch_semaphore_t stopping = dispatch_semaphore_create(0);
  input->duringClose = [stopping, firstNotifications] {
    dispatch_semaphore_signal(stopping);
    while (AudioSystem.notifications == firstNotifications) {
      [NSThread sleepForTimeInterval:0.001];
    }
  };

  self.fakeSessionManager.isActive = YES;
  XCTestExpectation *dropped = [self expectationWithDescription:@"setSessionActivity"];
  [AudioSystem setSessionActivity:NO
                       completion:^(NSError *error) {
                         XCTAssertEqual(error.code, AudioAPIErrorCodeSessionActivityChangeFailed);
                         [dropped fulfill];
                       }];
  dispatch_semaphore_wait(stopping, DISPATCH_TIME_FOREVER);
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  [self waitForExpectations:@[ dropped ] timeout:1.0];

  XCTAssertTrue(recorder->isIdle());

  [AudioSystem cleanup];
}

- (void)testAudioSystemCleansUpAnInstallThatWasNeverCleanedUp
{
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  SystemNotificationManager *firstSystemNotifications = AudioSystem.systemNotifications;
  NotificationRegistry *firstNotifications = AudioSystem.notifications;
  XCTAssertNotNil(firstSystemNotifications);
  XCTAssertNotNil(firstNotifications);
  self.fakeSessionManager.shouldManageSession = NO;

  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  XCTAssertTrue(self.fakeSessionManager.shouldManageSession);
  XCTAssertNotEqual(AudioSystem.systemNotifications, firstSystemNotifications);
  XCTAssertNotEqual(AudioSystem.notifications, firstNotifications);

  [AudioSystem cleanup];
  XCTAssertNil(AudioSystem.systemNotifications);
  XCTAssertNil(AudioSystem.notifications);
}

- (void)testNotificationCallsCompleteWhileNoInstallIsLive
{
  [AudioSystem cleanup];

  XCTestExpectation *shown = [self expectationWithDescription:@"show"];
  [AudioSystem showNotificationWithType:@"playback"
                                    key:@"key"
                                options:@{}
                             completion:^(NSError *error) {
                               XCTAssertEqual(error.code, AudioAPIErrorCodeNotificationShowFailed);
                               [shown fulfill];
                             }];
  XCTestExpectation *hidden = [self expectationWithDescription:@"hide"];
  [AudioSystem hideNotificationWithKey:@"key"
                            completion:^(NSError *error) {
                              XCTAssertNil(error);
                              [hidden fulfill];
                            }];
  [self waitForExpectations:@[ shown, hidden ] timeout:1.0];
}

- (void)testShowFailsOnARegistryThatWasCleanedUp
{
  [AudioSystem startWithEventDispatcher:std::make_shared<FakeEventDispatcher>()];
  NotificationRegistry *notifications = AudioSystem.notifications;
  [AudioSystem cleanup];

  XCTestExpectation *shown = [self expectationWithDescription:@"show"];
  [notifications showNotificationWithType:@"playback"
                                      key:@"key"
                                  options:@{}
                               completion:^(NSError *error) {
                                 XCTAssertEqual(
                                     error.code, AudioAPIErrorCodeNotificationShowFailed);
                                 [shown fulfill];
                               }];
  [self waitForExpectations:@[ shown ] timeout:1.0];
}

@end
