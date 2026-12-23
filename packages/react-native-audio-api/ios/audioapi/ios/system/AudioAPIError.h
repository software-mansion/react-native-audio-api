#pragma once

#import <Foundation/Foundation.h>

FOUNDATION_EXPORT NSErrorDomain const AudioAPIErrorDomain;

// TODO: add more granular lint rules selection depending on source type
// NOLINTNEXTLINE(modernize-use-using, cppcoreguidelines-use-enum-class, performance-enum-size)
typedef NS_ERROR_ENUM(AudioAPIErrorDomain, AudioAPIErrorCode){
    AudioAPIErrorCodeEngineHasNoGraph = 1,
    AudioAPIErrorCodeSessionActivationFailed,
    AudioAPIErrorCodeSessionActivityChangeFailed,
    AudioAPIErrorCodeInputFormatUnavailable,
    AudioAPIErrorCodeEngineStartFailed,
    AudioAPIErrorCodeVoiceProcessingChangeFailed,
    AudioAPIErrorCodeRecordingDisabled,
    AudioAPIErrorCodeMicrophoneUsageDescriptionMissing,
    AudioAPIErrorCodeInputDeviceNotFound,
    AudioAPIErrorCodePreferredInputRejected,
    AudioAPIErrorCodeNotificationKeyMissing,
    AudioAPIErrorCodeNotificationTypeMissing,
    AudioAPIErrorCodeNotificationTypeUnknown,
    AudioAPIErrorCodeNotificationShowFailed,
    AudioAPIErrorCodeNotificationHideFailed,
    AudioAPIErrorCodeNotInitialized,
};

/// @brief Builds the errors the iOS layer reports itself. The description comes from the code.
@interface AudioAPIError : NSObject

+ (NSError *)errorWithCode:(AudioAPIErrorCode)code;

/// @param detail What the failure concerns (a key, a device id), appended to the description.
+ (NSError *)errorWithCode:(AudioAPIErrorCode)code detail:(NSString *)detail;

/// @param systemError The error the system call returned; may be nil. JS gets its code and domain.
+ (NSError *)errorWithCode:(AudioAPIErrorCode)code systemError:(NSError *)systemError;

/// @brief Logs `failure` and hands it to the caller.
/// @param outError Receives `failure`; may be nil when the caller does not want the error.
/// @param failure The error to log and report.
/// @note Call this where the failure happens. A method relaying a callee's error passes its own
/// `outError` to the callee instead, so each error is logged once.
+ (void)fail:(NSError **)outError with:(NSError *)failure;

/// @return The message a JS rejection carries for `failure`: its description, led by the name of
/// the AVAudioSession error under it when it has one, e.g.
/// `[IsBusy] Failed to set audio session active state, code: 560030580`.
+ (NSString *)messageOf:(NSError *)failure;

/// @return The code a JS rejection carries for `failure`; Android rejects with the same codes.
+ (NSString *)codeOf:(NSError *)failure;

/// @brief Formats `error` and each error under it as `domain code: description`, outermost first,
/// joined by ` <- `.
/// @return The text the recorder sends to JS as its error message.
+ (NSString *)describe:(NSError *)error;

@end
