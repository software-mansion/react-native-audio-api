#import <AVFAudio/AVFAudio.h>
#import <XCTest/XCTest.h>
#import <objc/runtime.h>

#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioPermissions.h>

// TestableAudioPermissions always asks AVAudioSession, so the tests swap its
// shared instance.
@interface FakePermissionAVAudioSession : NSObject

@property(nonatomic, assign) AVAudioSessionRecordPermission recordPermission;
@property(nonatomic, assign) BOOL grantsRequest;
@property(nonatomic, assign) NSInteger requestCount;

@end

@implementation FakePermissionAVAudioSession

- (void)requestRecordPermission:(void (^)(BOOL granted))response {
  self.requestCount += 1;
  response(self.grantsRequest);
}

@end

static FakePermissionAVAudioSession *gFakePermissionSession = nil;

@interface AVAudioSession (AudioPermissionsTests)

+ (id)rna_permissions_test_sharedInstance;

@end

@implementation AVAudioSession (AudioPermissionsTests)

+ (id)rna_permissions_test_sharedInstance {
  return gFakePermissionSession ?: [self rna_permissions_test_sharedInstance];
}

@end

static void SwapSharedAudioSession(void) {
  method_exchangeImplementations(
      class_getClassMethod([AVAudioSession class], @selector(sharedInstance)),
      class_getClassMethod([AVAudioSession class],
                           @selector(rna_permissions_test_sharedInstance)));
}

static NSString *gMicrophoneUsageDescription = nil;

@interface TestableAudioPermissions : AudioPermissions
@end

@implementation TestableAudioPermissions

+ (NSString *)microphoneUsageDescription {
  return gMicrophoneUsageDescription;
}

// An iOS 17+ device would ask AVAudioApplication, which the tests do not fake.
+ (BOOL)usesAudioApplication {
  return NO;
}

@end

@interface AudioPermissionsTests : XCTestCase

@property(nonatomic, strong) FakePermissionAVAudioSession *session;

@end

@implementation AudioPermissionsTests

- (void)setUp {
  [super setUp];

  self.session = [[FakePermissionAVAudioSession alloc] init];
  gFakePermissionSession = self.session;
  gMicrophoneUsageDescription = @"Microphone usage";
  SwapSharedAudioSession();
}

- (void)tearDown {
  SwapSharedAudioSession();
  gFakePermissionSession = nil;
  gMicrophoneUsageDescription = nil;
  self.session = nil;

  [super tearDown];
}

- (void)testRequestFailsWithoutMicrophoneUsageDescription {
  gMicrophoneUsageDescription = nil;
  __block AudioPermissionStatus status = AudioPermissionStatusGranted;
  __block NSError *failure = nil;

  [TestableAudioPermissions requestRecordingPermissions:^(
                                AudioPermissionStatus result, NSError *error) {
    status = result;
    failure = error;
  }];

  XCTAssertNil(status);
  XCTAssertEqualObjects(failure.domain, AudioAPIErrorDomain);
  XCTAssertEqual(failure.code,
                 AudioAPIErrorCodeMicrophoneUsageDescriptionMissing);
  XCTAssertEqual(self.session.requestCount, 0);
}

- (void)testRequestReportsTheSystemAnswer {
  __block AudioPermissionStatus status = nil;
  __block NSError *failure = nil;
  void (^record)(AudioPermissionStatus, NSError *) =
      ^(AudioPermissionStatus result, NSError *error) {
        status = result;
        failure = error;
      };

  self.session.grantsRequest = YES;
  [TestableAudioPermissions requestRecordingPermissions:record];
  XCTAssertEqualObjects(status, AudioPermissionStatusGranted);
  XCTAssertNil(failure);

  self.session.grantsRequest = NO;
  [TestableAudioPermissions requestRecordingPermissions:record];
  XCTAssertEqualObjects(status, AudioPermissionStatusDenied);
  XCTAssertNil(failure);

  XCTAssertEqual(self.session.requestCount, 2);
}

- (void)testCheckMapsSessionStatuses {
  NSError *failure = nil;

  self.session.recordPermission = AVAudioSessionRecordPermissionUndetermined;
  XCTAssertEqualObjects(
      [TestableAudioPermissions checkRecordingPermissions:&failure],
      AudioPermissionStatusUndetermined);

  self.session.recordPermission = AVAudioSessionRecordPermissionGranted;
  XCTAssertEqualObjects(
      [TestableAudioPermissions checkRecordingPermissions:&failure],
      AudioPermissionStatusGranted);

  self.session.recordPermission = AVAudioSessionRecordPermissionDenied;
  XCTAssertEqualObjects(
      [TestableAudioPermissions checkRecordingPermissions:&failure],
      AudioPermissionStatusDenied);

  XCTAssertNil(failure);
}

@end
