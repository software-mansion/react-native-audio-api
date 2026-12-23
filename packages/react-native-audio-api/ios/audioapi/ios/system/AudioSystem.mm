#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/AudioSystem.h>
#import <audioapi/ios/system/SystemNotificationManager.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>
#import <audioapi/ios/utils/Dispatch.h>

#include <audioapi/core/inputs/ActiveRecorderHandle.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <utility>

/// Guards the two components. Held only to copy or swap them, never across a call, so no call
/// waits behind a teardown.
static std::mutex stateMutex;
/// Non-nil exactly while an install is live.
static SystemNotificationManager *_systemNotifications = nil;
static NotificationRegistry *_notifications = nil;

/// Changes on every start and cleanup. Queued work compares it with the value it was queued under:
/// the session and the engine are shared with the next install, which a leftover call must not
/// change.
static std::atomic<uint64_t> installToken{0};

/// Held to change `installToken`, and by queued session work from its token check through its
/// session call. Without it, a stale `setActive:NO` can pass its check, stall, and land after the
/// next install activated the shared session through `AudioEngine`, silencing it unnoticed.
/// Separate from `stateMutex` so JS calls never wait on a session call; never held across
/// `RunOnMainQueueSync`, as `cleanup` can wait for it on the main thread.
static std::mutex sessionMutex;

/// For session calls that can block. Serial, so the last call made is the last one applied. Never
/// wait on it: its work waits for the main queue.
static dispatch_queue_t sessionQueue()
{
  static dispatch_queue_t queue =
      dispatch_queue_create("com.swmansion.audioapi.SessionQueue", DISPATCH_QUEUE_SERIAL);
  return queue;
}

@interface AudioSystem ()

/// The live install's components, copied under `stateMutex`; nil while no install is live.
@property (class, nonatomic, readonly, nullable) SystemNotificationManager *systemNotifications;
@property (class, nonatomic, readonly, nullable) NotificationRegistry *notifications;

@end

@implementation AudioSystem

+ (void)startWithEventDispatcher:(std::shared_ptr<audioapi::EventDispatcher>)eventDispatcher
{
  // A host with no teardown hook (NitroUI) never calls `cleanup`.
  [self cleanup];

  SystemNotificationManager *systemNotifications =
      [[SystemNotificationManager alloc] initWithEventDispatcher:eventDispatcher];
  NotificationRegistry *notifications =
      [[NotificationRegistry alloc] initWithEventDispatcher:eventDispatcher];

  std::scoped_lock lock(sessionMutex, stateMutex);
  _systemNotifications = systemNotifications;
  _notifications = notifications;
  ++installToken;
}

+ (void)cleanup
{
  SystemNotificationManager *systemNotifications = nil;
  NotificationRegistry *notifications = nil;
  {
    std::scoped_lock lock(sessionMutex, stateMutex);
    systemNotifications = std::exchange(_systemNotifications, nil);
    notifications = std::exchange(_notifications, nil);
    ++installToken;
  }

  // First: it finalizes the recording and deactivates the session.
  [[AudioEngine sharedInstance] cleanup];
  [systemNotifications cleanup];
  [notifications cleanup];
  [[AudioSessionManager sharedInstance] cleanup];
}

+ (SystemNotificationManager *)systemNotifications
{
  std::scoped_lock lock(stateMutex);
  return _systemNotifications;
}

+ (NotificationRegistry *)notifications
{
  std::scoped_lock lock(stateMutex);
  return _notifications;
}

#pragma mark - Session

+ (NSNumber *)devicePreferredSampleRate
{
  return [[AudioSessionManager sharedInstance] getDevicePreferredSampleRate];
}

+ (NSNumber *)systemVolume
{
  return [[AudioSessionManager sharedInstance] getSystemVolume];
}

+ (void)setSessionActivity:(BOOL)active completion:(AudioSystemCompletion)completion
{
  const uint64_t token = installToken;

  dispatch_async(sessionQueue(), ^{
    if (!active && installToken == token) {
      (void)audioapi::ActiveRecorderHandle::global().stopAndReturnInfo();
    }

    std::unique_lock lock(sessionMutex);
    // Checked after the stop, which finalizes a file and can outlast a reload.
    if (installToken != token) {
      lock.unlock();
      completion([AudioAPIError errorWithCode:AudioAPIErrorCodeSessionActivityChangeFailed]);
      return;
    }

    AudioSessionManager *session = [AudioSessionManager sharedInstance];
    const BOOL managedSessionWasActive = session.shouldManageSession && session.isActive;

    NSError *error = nil;
    const BOOL succeeded = [session setActive:active error:&error];
    lock.unlock();

    // Not `succeeded`: a deactivation that fails as busy still leaves the session inactive.
    if (!active && managedSessionWasActive && !session.isActive) {
      RunOnMainQueueSync(^{
        if (installToken != token) {
          return;
        }
        [session markInactive];
        [[AudioEngine sharedInstance] onSessionDeactivated];
      });
    }

    completion(
        succeeded ? nil
                  : [AudioAPIError errorWithCode:AudioAPIErrorCodeSessionActivityChangeFailed
                                     systemError:error]);
  });
}

+ (void)setSessionCategory:(NSString *)category
                          mode:(NSString *)mode
                       options:(NSArray<NSString *> *)options
                  allowHaptics:(BOOL)allowHaptics
    notifyOthersOnDeactivation:(BOOL)notifyOthersOnDeactivation
{
  AudioSessionManager *session = [AudioSessionManager sharedInstance];
  session.shouldManageSession = true;
  [session setAudioSessionOptions:category
                             mode:mode
                          options:options
                     allowHaptics:allowHaptics
       notifyOthersOnDeactivation:notifyOthersOnDeactivation];
}

+ (void)disableSessionManagement
{
  [[AudioSessionManager sharedInstance] disableSessionManagement];
}

+ (void)observeAudioInterruptions:(BOOL)enabled
{
  [self.systemNotifications observeAudioInterruptions:enabled];
}

+ (void)observeRecordingInterruptions:(BOOL)enabled
{
  [self.systemNotifications observeRecordingInterruptions:enabled];
}

+ (BOOL)isRecordingInterrupted
{
  return [[AudioEngine sharedInstance] isInputInterrupted];
}

+ (void)activelyReclaimSession:(BOOL)enabled
{
  [self.systemNotifications activelyReclaimSession:enabled];
}

+ (void)observeVolumeChanges:(BOOL)enabled
{
  [self.systemNotifications observeVolumeChanges:enabled];
}

#pragma mark - Permissions

+ (void)requestRecordingPermissions:
    (void (^)(AudioPermissionStatus _Nullable status, NSError *_Nullable error))completion
{
  [AudioPermissions requestRecordingPermissions:completion];
}

+ (AudioPermissionStatus)checkRecordingPermissions:(NSError **)error
{
  return [AudioPermissions checkRecordingPermissions:error];
}

+ (AudioPermissionStatus)notificationPermissionStatus
{
  return AudioPermissionStatusGranted;
}

#pragma mark - Routing

+ (void)getDevicesInfo:(void (^)(NSDictionary *devicesInfo))completion
{
  dispatch_async(
      sessionQueue(), ^{ completion([[AudioSessionManager sharedInstance] devicesInfo]); });
}

+ (void)setInputDevice:(NSString *)deviceId completion:(AudioSystemCompletion)completion
{
  const uint64_t token = installToken;

  dispatch_async(sessionQueue(), ^{
    if (installToken != token) {
      completion([AudioAPIError errorWithCode:AudioAPIErrorCodePreferredInputRejected]);
      return;
    }

    NSError *error = nil;
    [[AudioSessionManager sharedInstance] setInputDevice:deviceId error:&error];
    completion(error);
  });
}

#pragma mark - Notifications

+ (void)showNotificationWithType:(NSString *)type
                             key:(NSString *)key
                         options:(NSDictionary *)options
                      completion:(AudioSystemCompletion)completion
{
  NotificationRegistry *notifications = self.notifications;
  if (notifications == nil) {
    completion([AudioAPIError errorWithCode:AudioAPIErrorCodeNotInitialized]);
    return;
  }
  [notifications showNotificationWithType:type key:key options:options completion:completion];
}

+ (void)hideNotificationWithKey:(NSString *)key completion:(AudioSystemCompletion)completion
{
  NotificationRegistry *notifications = self.notifications;
  if (notifications == nil) {
    completion([AudioAPIError errorWithCode:AudioAPIErrorCodeNotInitialized]);
    return;
  }
  [notifications hideNotificationWithKey:key completion:completion];
}

@end
