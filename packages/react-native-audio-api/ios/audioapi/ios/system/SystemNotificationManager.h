#pragma once

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

#include <audioapi/events/AudioEventSink.h>

#include <memory>

@class AudioEngine;
@class AudioSessionManager;

@interface SystemNotificationManager : NSObject

@property (nonatomic, weak) AudioEngine *audioEngine;
@property (nonatomic, weak) AudioSessionManager *audioSessionManager;
@property (nonatomic, weak) NSNotificationCenter *notificationCenter;

@property (nonatomic, assign) bool isInterrupted;
@property (nonatomic, strong) NSTimer *hintPollingTimer;
@property (nonatomic, assign) bool hadConfigurationChange;
@property (nonatomic, assign) bool audioInterruptionsObserved;
/// Main queue. Set when AVAudioSession posts InterruptionEnded (or the secondary-audio
/// equivalent), cleared by the next begin. A foreground retry runs only while it is set.
@property (nonatomic, assign) bool interruptionEndedDelivered;
/// Main queue. `AVAudioSessionInterruptionOptionShouldResume` of the current interruption's
/// ended notification. Nil until it arrives, and again once the engine accepts the next begin,
/// so a later secondary-audio end never replays an earlier interruption's hint; nil resumes.
@property (nonatomic, strong) NSNumber *interruptionShouldResume;
@property (nonatomic, assign) bool volumeChangesObserved;
@property (nonatomic, assign) bool wasOtherAudioPlaying;

/// @param eventSink receives the interruption, route and volume events.
- (instancetype)initWithAudioEngine:(AudioEngine *)audioEngine
                audioSessionManager:(AudioSessionManager *)audioSessionManager
                          eventSink:(std::shared_ptr<audioapi::AudioEventSink>)eventSink
    NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
/// @brief The app's manager, built on first use over the shared engine and session manager; its
/// events go to `IOSAudioPlatform`'s sink.
+ (instancetype)sharedInstance;
/// @brief Starts handling route changes, interruptions, media-services resets and engine
/// configuration changes, which the engine recovers through and JS hears as events, for as long as
/// the app runs. Further calls do nothing; `cleanup` keeps it.
- (void)startObservingSystem;
/// @brief Stops observing what JS asked for (interruptions, secondary audio, volume) and forgets
/// the interruption in progress, as in a newly started app. Blocks until the main queue ran it.
- (void)cleanup;

- (void)observeAudioInterruptions:(BOOL)enabled;
- (void)activelyReclaimSession:(BOOL)enabled;
- (void)observeVolumeChanges:(BOOL)enabled;
- (void)observeValueForKeyPath:(NSString *)keyPath
                      ofObject:(id)object
                        change:(NSDictionary *)change
                       context:(void *)context;

@end
