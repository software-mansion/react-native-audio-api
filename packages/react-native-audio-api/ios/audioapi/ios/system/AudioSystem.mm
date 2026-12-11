#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/AudioSystem.h>
#import <audioapi/ios/system/SystemNotificationManager.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>
#import <audioapi/ios/utils/Dispatch.h>

#import <os/lock.h>

#include <audioapi/core/inputs/ActiveRecorderHandle.h>

/// Guards the two components. Held only to copy or swap them, never across a call, so no call
/// waits behind a teardown.
static os_unfair_lock stateLock = OS_UNFAIR_LOCK_INIT;
/// Non-nil exactly while an install is live.
static SystemNotificationManager *_systemNotifications = nil;
static NotificationRegistry *_notifications = nil;

@interface AudioSystem ()

/// The live install's components, copied under `stateLock`; nil while no install is live.
@property (class, nonatomic, readonly, nullable) SystemNotificationManager *systemNotifications;
@property (class, nonatomic, readonly, nullable) NotificationRegistry *notifications;

@end

@implementation AudioSystem

+ (void)initializeWithEventDispatcher:(std::shared_ptr<audioapi::AudioEventDispatcher>)events
{
  // A host with no teardown hook (NitroUI) never calls `cleanup`.
  [self cleanup];

  SystemNotificationManager *systemNotifications =
      [[SystemNotificationManager alloc] initWithEventDispatcher:events];
  NotificationRegistry *notifications =
      [[NotificationRegistry alloc] initWithEventDispatcher:events];

  os_unfair_lock_lock(&stateLock);
  _systemNotifications = systemNotifications;
  _notifications = notifications;
  os_unfair_lock_unlock(&stateLock);
}

+ (void)cleanup
{
  os_unfair_lock_lock(&stateLock);
  SystemNotificationManager *systemNotifications = _systemNotifications;
  NotificationRegistry *notifications = _notifications;
  _systemNotifications = nil;
  _notifications = nil;
  os_unfair_lock_unlock(&stateLock);

  // First: it finalizes the recording and deactivates the session.
  [[AudioEngine sharedInstance] cleanup];
  [systemNotifications cleanup];
  [notifications cleanup];
  [[AudioSessionManager sharedInstance] cleanup];
}

+ (SystemNotificationManager *)systemNotifications
{
  os_unfair_lock_lock(&stateLock);
  SystemNotificationManager *systemNotifications = _systemNotifications;
  os_unfair_lock_unlock(&stateLock);
  return systemNotifications;
}

+ (NotificationRegistry *)notifications
{
  os_unfair_lock_lock(&stateLock);
  NotificationRegistry *notifications = _notifications;
  os_unfair_lock_unlock(&stateLock);
  return notifications;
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
  RunInBackground(^{
    if (!active) {
      audioapi::ActiveRecorderHandle::global().stopAndReturnInfo();
    }

    AudioSessionManager *session = [AudioSessionManager sharedInstance];
    const BOOL managedSessionWasActive = session.shouldManageSession && session.isActive;

    NSError *error = nil;
    if (![session setActive:active error:&error]) {
      completion([AudioAPIError sessionActivityChangeFailed:error]);
      return;
    }

    if (!active && managedSessionWasActive) {
      RunOnMainQueueSync(^{
        [session markInactive];
        [[AudioEngine sharedInstance] onSessionDeactivated];
      });
    }

    completion(nil);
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
  RunInBackground(^{ completion([[AudioSessionManager sharedInstance] devicesInfo]); });
}

+ (void)setInputDevice:(NSString *)deviceId completion:(AudioSystemCompletion)completion
{
  RunInBackground(^{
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
  [self.notifications showNotificationWithType:type key:key options:options completion:completion];
}

+ (void)hideNotificationWithKey:(NSString *)key completion:(AudioSystemCompletion)completion
{
  [self.notifications hideNotificationWithKey:key completion:completion];
}

+ (void)isNotificationActiveWithKey:(NSString *)key completion:(void (^)(BOOL isActive))completion
{
  [self.notifications isNotificationActiveWithKey:key completion:completion];
}

@end
