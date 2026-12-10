#pragma once

#import <Foundation/Foundation.h>
#import <audioapi/ios/system/notification/BaseNotification.h>

#include <audioapi/events/AudioEventSink.h>
#include <audioapi/system/SystemTypes.h>

#include <memory>

/**
 * NotificationRegistry
 *
 * Central manager for all notification types.
 * Manages registration, lifecycle, and routing of notification implementations.
 *
 * The main queue owns the notifications: call every method below except the initializer,
 * `sharedInstance` and `cleanup` on it.
 */
@interface NotificationRegistry : NSObject

/// @param eventSink receives the events of the notifications' controls.
- (instancetype)initWithEventSink:(std::shared_ptr<audioapi::AudioEventSink>)eventSink
    NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
/// @brief The app's registry, built on first use; the controls' events go to
/// `IOSAudioPlatform`'s sink.
+ (instancetype)sharedInstance;

/**
 * Show a notification. Creates it if it doesn't exist.
 * @param type The type of a notification it creates; ignored when @p key already exists
 * @param key The notification key
 * @param options Options for showing the notification
 * @return YES if successful, NO otherwise
 */
- (BOOL)showNotificationWithType:(audioapi::NotificationType)type
                             key:(NSString *)key
                         options:(NSDictionary *)options;

/**
 * Hide a notification.
 * @param key The notification key
 * @return YES if successful, NO otherwise
 */
- (BOOL)hideNotificationWithKey:(NSString *)key;

/**
 * Check if a notification is active.
 * @param key The notification key
 */
- (BOOL)isNotificationActiveWithKey:(NSString *)key;

/**
 * Cleans up every notification and cancels the artwork loads, as in a newly started app. Blocks
 * until the main queue has run it.
 */
- (void)cleanup;

@end
