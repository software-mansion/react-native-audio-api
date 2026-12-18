#pragma once

#import <Foundation/Foundation.h>

/**
 * BaseNotification protocol
 *
 * Interface that all notification types must implement.
 */
@protocol BaseNotification <NSObject>

@required

/**
 * Set up the notification.
 * @param options Setup options (can be nil)
 * @return YES if successful
 */
- (BOOL)setUpWithOptions:(NSDictionary *)options;

/**
 * Show the notification (sets metadata on iOS).
 * @param options Notification options
 * @return YES if successful
 */
- (BOOL)showWithOptions:(NSDictionary *)options;

/**
 * Hide the notification (clears metadata on iOS).
 * @return YES if successful
 */
- (BOOL)hide;

/**
 * Clean up and release resources.
 */
- (void)cleanup;

/**
 * Get notification type identifier.
 * @return Type identifier (e.g., "playback", "recording")
 */
- (NSString *)getNotificationType;

@end
