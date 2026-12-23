#pragma once

#import <Foundation/Foundation.h>
#import <audioapi/ios/system/AudioPermissions.h>

#include <memory>

namespace audioapi {
class EventDispatcher;
} // namespace audioapi

NS_ASSUME_NONNULL_BEGIN

/// Receives nil on success, otherwise an `AudioAPIErrorDomain` error.
// NOLINTNEXTLINE(modernize-use-using)
typedef void (^AudioSystemCompletion)(NSError *_Nullable error);

/// The library's iOS system integration, the one entry point a host module calls. Process-wide:
/// the session and the engine outlive a JS reload; the observers live from
/// `startWithEventDispatcher:` to `cleanup`. Safe to call from any thread, except that the host
/// runs `startWithEventDispatcher:` and `cleanup` one at a time.
@interface AudioSystem : NSObject

/// Starts observing the system; its events go to @p eventDispatcher. Runs `cleanup` first when the
/// previous start never did, so a host without a teardown hook (NitroUI) can skip it.
+ (void)startWithEventDispatcher:(std::shared_ptr<audioapi::EventDispatcher>)eventDispatcher;
/// Stops the recording, the engine and every observer, and restores the session's defaults.
+ (void)cleanup;

#pragma mark - Session

+ (NSNumber *)devicePreferredSampleRate;
+ (NSNumber *)systemVolume;

/// Deactivating finalizes a live recording first, since deactivation would corrupt its file.
/// Calls @p completion on a background queue.
+ (void)setSessionActivity:(BOOL)active completion:(AudioSystemCompletion)completion;

/// Also turns session management back on after `disableSessionManagement`.
+ (void)setSessionCategory:(NSString *)category
                          mode:(NSString *)mode
                       options:(NSArray<NSString *> *)options
                  allowHaptics:(BOOL)allowHaptics
    notifyOthersOnDeactivation:(BOOL)notifyOthersOnDeactivation;

+ (void)disableSessionManagement;
+ (void)observeAudioInterruptions:(BOOL)enabled;
+ (void)observeRecordingInterruptions:(BOOL)enabled;
+ (BOOL)isRecordingInterrupted;
+ (void)activelyReclaimSession:(BOOL)enabled;
+ (void)observeVolumeChanges:(BOOL)enabled;

#pragma mark - Permissions

+ (void)requestRecordingPermissions:
    (void (^)(AudioPermissionStatus _Nullable status, NSError *_Nullable error))completion;
+ (nullable AudioPermissionStatus)checkRecordingPermissions:(NSError **)error;
/// Always granted: the lock-screen controls need no permission on iOS.
+ (AudioPermissionStatus)notificationPermissionStatus;

#pragma mark - Routing

/// See `-[AudioSessionManager devicesInfo]`. Calls @p completion on a background queue.
+ (void)getDevicesInfo:(void (^)(NSDictionary *devicesInfo))completion;
/// A nil @p deviceId lets the system choose. Calls @p completion on a background queue.
+ (void)setInputDevice:(nullable NSString *)deviceId completion:(AudioSystemCompletion)completion;

#pragma mark - Notifications

/// Both call @p completion on the main queue, or in place with `AudioAPIErrorCodeNotInitialized`
/// while no install is live.
+ (void)showNotificationWithType:(NSString *)type
                             key:(NSString *)key
                         options:(NSDictionary *)options
                      completion:(AudioSystemCompletion)completion;
+ (void)hideNotificationWithKey:(NSString *)key completion:(AudioSystemCompletion)completion;

@end

NS_ASSUME_NONNULL_END
