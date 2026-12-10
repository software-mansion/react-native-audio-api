#pragma once

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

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
/// The process's manager, created on first use; reloads keep it.
+ (instancetype)sharedInstance;
/// Makes @p instance the shared manager, also when `sharedInstance` has already created one.
+ (void)setSharedInstanceForTesting:(AudioSessionManager *)instance;

/// Restores the options a new manager has, keeping the object.
- (void)cleanup;

- (void)setAudioSessionOptions:(NSString *)category
                          mode:(NSString *)mode
                       options:(NSArray *)options
                  allowHaptics:(BOOL)allowHaptics
    notifyOthersOnDeactivation:(BOOL)notifyOthersOnDeactivation;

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

/// The session's inputs and outputs, each an array of `{name, category, id}`, under
/// `availableInputs`, `currentInputs`, `availableOutputs` and `currentOutputs`.
- (NSDictionary<NSString *, NSArray<NSDictionary *> *> *)devicesInfo;
- (NSArray<NSDictionary *> *)parseDeviceList:(NSArray<AVAudioSessionPortDescription *> *)devices;
/// A nil @p deviceId clears the preferred input, so the system chooses again.
/// @param error Receives an `AudioAPIErrorDomain` error when no input has @p deviceId or the
/// session rejects it; may be nil.
- (BOOL)setInputDevice:(NSString *)deviceId error:(NSError **)error;

- (double)outputLatencySeconds;
- (double)inputLatencySeconds;
- (double)ioBufferDurationSeconds;

@end
