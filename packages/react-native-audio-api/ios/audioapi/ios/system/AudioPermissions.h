#pragma once

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// A recording permission state; each value is the name JS uses for it.
// Plain Objective-C, so the header stays importable outside C++.
// NOLINTNEXTLINE(modernize-use-using)
typedef NSString *AudioPermissionStatus NS_TYPED_ENUM;
FOUNDATION_EXPORT AudioPermissionStatus const AudioPermissionStatusUndetermined;
FOUNDATION_EXPORT AudioPermissionStatus const AudioPermissionStatusGranted;
FOUNDATION_EXPORT AudioPermissionStatus const AudioPermissionStatusDenied;

/// @brief The app's microphone permission, through AVAudioApplication on iOS 17+ devices and
/// AVAudioSession elsewhere.
@interface AudioPermissions : NSObject

/// Shows the system prompt when the user has not answered it yet.
/// @param completion Runs on an arbitrary queue with the resulting status, or with an
/// `AudioAPIErrorDomain` error when the library was built without the recorder or the app's
/// Info.plist has no `NSMicrophoneUsageDescription` (asking without it terminates the app).
+ (void)requestRecordingPermissions:
    (void (^)(AudioPermissionStatus _Nullable status, NSError *_Nullable error))completion;

/// @param error Receives an `AudioAPIErrorDomain` error when the library was built without the
/// recorder; may be nil.
/// @return The current status, or nil with `error` set.
+ (nullable AudioPermissionStatus)checkRecordingPermissions:(NSError **)error;

#ifndef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
/// @return The current status. For code that is itself compiled only with the recorder, where
/// `checkRecordingPermissions:` cannot fail.
+ (AudioPermissionStatus)recordingPermissionStatus;
#endif

@end

NS_ASSUME_NONNULL_END
