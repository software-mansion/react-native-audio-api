#pragma once

#import <Foundation/Foundation.h>

#include <audioapi/system/PermissionStatus.h>

#include <optional>

/// The app's recording permission. Holds no state: every call asks the system.
@interface AudioPermissions : NSObject

/// Blocks until the user answers the permission dialog.
/// @return `Granted` or `Denied`; nullopt with @p error set when recording is compiled out, or
/// when Info.plist has no NSMicrophoneUsageDescription (asking without it terminates the app).
+ (std::optional<audioapi::PermissionStatus>)requestRecordingPermissions:(NSError **)error;
/// @return nullopt with @p error set when recording is compiled out.
+ (std::optional<audioapi::PermissionStatus>)checkRecordingPermissions:(NSError **)error;
#ifndef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
+ (audioapi::PermissionStatus)checkRecordingPermissions;
#endif

@end
