#pragma once

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

#include <memory>

namespace audioapi {
class EventDispatcher;
} // namespace audioapi

@interface SystemNotificationManager : NSObject

@property (nonatomic, weak) NSNotificationCenter *notificationCenter;

@property (nonatomic, assign) bool isInterrupted;
@property (nonatomic, strong) NSTimer *hintPollingTimer;
@property (nonatomic, assign) bool hadConfigurationChange;
@property (nonatomic, assign) bool audioInterruptionsObserved;
/// `observeRecordingInterruptions`: the same session interruptions, emitted only while a recorder
/// captures. `ended` carries `shouldResume` unless the engine, shared with playback, stayed paused.
/// Main queue.
@property (nonatomic, assign) bool recordingInterruptionsObserved;
/// Main queue. Set when AVAudioSession posts InterruptionEnded (or the secondary-audio
/// equivalent), cleared by the next begin. A foreground retry runs only while it is set.
@property (nonatomic, assign) bool interruptionEndedDelivered;
/// Main queue. `AVAudioSessionInterruptionOptionShouldResume` of the current interruption's
/// ended notification. Nil until it arrives, and again once the engine accepts the next begin,
/// so a later secondary-audio end never replays an earlier interruption's hint; nil resumes.
@property (nonatomic, strong) NSNumber *interruptionShouldResume;
@property (nonatomic, assign) bool volumeChangesObserved;
@property (nonatomic, assign) bool wasOtherAudioPlaying;

/// @param eventDispatcher Receives the session's events (interruptions, route and volume changes).
- (instancetype)initWithEventDispatcher:(std::shared_ptr<audioapi::EventDispatcher>)eventDispatcher
    NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
/// Stops observing the system: unregisters every observer and stops the secondary-audio polling.
- (void)cleanup;

- (void)observeAudioInterruptions:(BOOL)enabled;
/// Emits `began` when turned on while the recording is already interrupted.
- (void)observeRecordingInterruptions:(BOOL)enabled;
- (void)activelyReclaimSession:(BOOL)enabled;
- (void)observeVolumeChanges:(BOOL)enabled;
- (void)observeValueForKeyPath:(NSString *)keyPath
                      ofObject:(id)object
                        change:(NSDictionary *)change
                       context:(void *)context;

@end
