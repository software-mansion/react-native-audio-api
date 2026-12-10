#pragma once

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

#include <audioapi/system/SystemTypes.h>

@interface AudioSessionManager : NSObject

@property (nonatomic, weak) AVAudioSession *audioSession;

// State tracking
@property (nonatomic, assign) bool isActive;
@property (nonatomic, assign) bool shouldManageSession;

// Session configuration options (desired by user)
@property (nonatomic, assign) AVAudioSessionMode desiredMode;
@property (nonatomic, assign) AVAudioSessionCategory desiredCategory;
@property (nonatomic, assign) AVAudioSessionCategoryOptions desiredOptions;
@property (nonatomic, assign) bool allowHapticsAndSounds;
@property (nonatomic, assign) bool notifyOthersOnDeactivation;

- (instancetype)init;
/// @brief The app's session manager, built on first use.
+ (instancetype)sharedInstance;
/// @brief Makes `sharedInstance` return @p instance from now on. Tests only: a test that puts a
/// fake there saves `sharedInstance` first and puts it back afterwards, since nothing rebuilds the
/// app's instance. Not thread-safe against a concurrent `sharedInstance`.
+ (void)setSharedInstanceForTesting:(AudioSessionManager *)instance;

/// @brief Deactivates the library-managed session and restores the defaults: the playback
/// category, library-managed, one render quantum of IO buffer.
- (void)cleanup;

- (void)setSessionOptions:(const audioapi::IOSSessionOptions &)sessionOptions;

- (bool)configureAudioSession:(NSError **)outError;
/// Ensures the library-managed session is active. In external owner mode this is a no-op.
- (bool)ensureActive:(bool)force error:(NSError **)error;
- (bool)setActive:(bool)active error:(NSError **)error;
/// Drops the cached active-state flag without reclaiming external ownership.
- (void)markInactive;
/// Switches the manager into external owner mode and stops all session mutations.
- (void)disableSessionManagement;

/// Asks the session for an IO buffer of @p frames (in frames of the session's own rate).
/// One buffer duration serves the whole process and nothing is tracked per caller: the latest
/// request simply replaces the previous one.
- (void)setPreferredIOBufferFrames:(int)frames;
/// Asks for one render quantum again, the default of an interactive context.
- (void)resetPreferredIOBufferFrames;

- (NSNumber *)getDevicePreferredSampleRate;
- (NSNumber *)getSystemVolume;
- (NSString *)inputDiagnosticsSnapshot;

/// @return `parseDeviceList:` entries under `availableInputs`, `availableOutputs`,
/// `currentInputs` and `currentOutputs`.
- (NSDictionary<NSString *, NSArray<NSDictionary *> *> *)devicesInfo;
- (NSArray<NSDictionary *> *)parseDeviceList:(NSArray<AVAudioSessionPortDescription *> *)devices;
/// A nil @p deviceId clears the preferred input, so the system chooses again.
- (BOOL)setInputDevice:(NSString *)deviceId error:(NSError **)error;

- (double)outputLatencySeconds;
- (double)inputLatencySeconds;
- (double)ioBufferDurationSeconds;

@end
