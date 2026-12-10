#import <audioapi/ios/system/IOSAudioPlatform.h>
#import <audioapi/ios/system/notification/ArtworkLoader.h>
#import <audioapi/ios/system/notification/NotificationQueueAssertions.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>
#import <audioapi/ios/system/notification/PlaybackNotification.h>
#define LOG_MODULE NotificationRegistry
#import <audioapi/ios/utils/IOSUtils.h>
#import <audioapi/ios/utils/Log.h>

#include <audioapi/events/AudioEventSink.h>

#include <memory>
#include <utility>

@implementation NotificationRegistry {
  NSMutableDictionary<NSString *, id<BaseNotification>> *_notifications;
  ArtworkLoader *_artworkLoader;
  std::shared_ptr<audioapi::AudioEventSink> _eventSink;
}

- (instancetype)initWithEventSink:(std::shared_ptr<audioapi::AudioEventSink>)eventSink
{
  if (self = [super init]) {
    _eventSink = std::move(eventSink);
    _notifications = [[NSMutableDictionary alloc] init];
    _artworkLoader = [[ArtworkLoader alloc] init];
  }

  return self;
}

+ (instancetype)sharedInstance
{
  static NotificationRegistry *sharedInstance = nil;
  static dispatch_once_t onceToken;
  dispatch_once(&onceToken, ^{
    sharedInstance = [[NotificationRegistry alloc]
        initWithEventSink:audioapi::IOSAudioPlatform::shared().eventSink()];
  });
  return sharedInstance;
}

- (void)cleanup
{
  // Synchronous, so it cannot race work already queued.
  audioapi::runOnMainThread(^{
    [self cleanupOnMainQueue];
    // Cancels the loads in flight; the next notification loads through a new session.
    [self->_artworkLoader cleanup];
    self->_artworkLoader = [[ArtworkLoader alloc] init];
  });
}

- (BOOL)showNotificationWithType:(audioapi::NotificationType)type
                             key:(NSString *)key
                         options:(NSDictionary *)options
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  if (!key) {
    AUDIO_LOG_ERROR("Invalid key");
    return false;
  }

  id<BaseNotification> notification = _notifications[key];

  bool created = false;
  if (!notification) {
    // iOS needs no recording notification: the `audio` background mode keeps a recording alive
    // and the system shows its own indicator, so cross-platform callers get a no-op.
    if (type == audioapi::NotificationType::Recording) {
      return true;
    }

    notification = [self createNotificationForType:type];

    if (!notification) {
      AUDIO_LOG_ERROR("Unsupported notification type for: %{public}@", key);
      return false;
    }

    _notifications[key] = notification;
    created = true;
  }

  BOOL success = [notification showWithOptions:options];

  if (created && !success) {
    AUDIO_LOG_ERROR("Failed to show notification: %{public}@", key);
  }

  return success;
}

- (BOOL)hideNotificationWithKey:(NSString *)key
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  id<BaseNotification> notification = _notifications[key];

  if (!notification) {
    return true;
  }

  BOOL success = [notification hide];

  if (!success) {
    AUDIO_LOG_ERROR("Failed to hide notification: %{public}@", key);
  }

  return success;
}

- (BOOL)isNotificationActiveWithKey:(NSString *)key
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  id<BaseNotification> notification = _notifications[key];
  return notification != nil && [notification isActive];
}

#pragma mark - Private Methods

- (void)cleanupOnMainQueue
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  for (id<BaseNotification> notification in [_notifications allValues]) {
    [notification cleanup];
  }

  [_notifications removeAllObjects];
}

/// nil for a type iOS has no notification for.
- (id<BaseNotification>)createNotificationForType:(audioapi::NotificationType)type
{
  if (type == audioapi::NotificationType::Playback) {
    return [[PlaybackNotification alloc] initWithEventSink:_eventSink artworkLoader:_artworkLoader];
  }
  return nil;
}

@end
