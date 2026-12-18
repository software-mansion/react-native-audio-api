#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/notification/ArtworkLoader.h>
#import <audioapi/ios/system/notification/NotificationQueueAssertions.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>
#import <audioapi/ios/system/notification/PlaybackNotification.h>
#import <audioapi/ios/utils/Dispatch.h>

@implementation NotificationRegistry {
  NSMutableDictionary<NSString *, id<BaseNotification>> *_notifications;
  ArtworkLoader *_artworkLoader;
  std::shared_ptr<audioapi::EventDispatcher> _eventDispatcher;
  /// Main queue.
  BOOL _isCleanedUp;
}

- (instancetype)initWithEventDispatcher:(std::shared_ptr<audioapi::EventDispatcher>)eventDispatcher
{
  if (self = [super init]) {
    _eventDispatcher = std::move(eventDispatcher);
    _notifications = [[NSMutableDictionary alloc] init];
    _artworkLoader = [[ArtworkLoader alloc] init];
  }

  return self;
}

- (void)showNotificationWithType:(NSString *)type
                             key:(NSString *)key
                         options:(NSDictionary *)options
                      completion:(void (^)(NSError *_Nullable error))completion
{
  dispatch_async(dispatch_get_main_queue(), ^{
    completion([self showNotificationOnMainQueueWithType:type key:key options:options]);
  });
}

- (void)hideNotificationWithKey:(NSString *)key
                     completion:(void (^)(NSError *_Nullable error))completion
{
  dispatch_async(
      dispatch_get_main_queue(), ^{ completion([self hideNotificationOnMainQueueWithKey:key]); });
}

- (void)cleanup
{
  // Synchronous, so teardown cannot race work already queued.
  RunOnMainQueueSync(^{ [self cleanupOnMainQueue]; });
}

#pragma mark - Private Methods

- (NSError *)showNotificationOnMainQueueWithType:(NSString *)type
                                             key:(NSString *)key
                                         options:(NSDictionary *)options
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  if (key == nil) {
    return [AudioAPIError errorWithCode:AudioAPIErrorCodeNotificationKeyMissing];
  }

  id<BaseNotification> notification = _notifications[key];

  if (notification == nil) {
    // iOS needs no recording notification: the `audio` background mode keeps a recording alive
    // and the system shows its own indicator, so cross-platform callers get a no-op.
    if ([type isEqualToString:@"recording"]) {
      return nil;
    }

    if (type == nil) {
      return [AudioAPIError errorWithCode:AudioAPIErrorCodeNotificationTypeMissing detail:key];
    }

    // Nothing would clean up a notification created now, and the artwork loader is shut down.
    if (_isCleanedUp) {
      return [AudioAPIError errorWithCode:AudioAPIErrorCodeNotificationShowFailed detail:key];
    }

    notification = [self createNotificationForType:type];

    if (notification == nil) {
      return [AudioAPIError errorWithCode:AudioAPIErrorCodeNotificationTypeUnknown detail:type];
    }

    _notifications[key] = notification;
  }

  return [notification showWithOptions:options]
      ? nil
      : [AudioAPIError errorWithCode:AudioAPIErrorCodeNotificationShowFailed detail:key];
}

- (NSError *)hideNotificationOnMainQueueWithKey:(NSString *)key
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  id<BaseNotification> notification = _notifications[key];

  // Nothing to hide: never shown, already hidden, or a recording notification (a no-op on iOS).
  if (notification == nil) {
    return nil;
  }

  return [notification hide]
      ? nil
      : [AudioAPIError errorWithCode:AudioAPIErrorCodeNotificationHideFailed detail:key];
}

- (void)cleanupOnMainQueue
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  _isCleanedUp = YES;

  for (id<BaseNotification> notification in [_notifications allValues]) {
    [notification cleanup];
  }

  [_notifications removeAllObjects];
  [_artworkLoader cleanup];
}

- (id<BaseNotification>)createNotificationForType:(NSString *)type
{
  if ([type isEqualToString:@"playback"]) {
    return [[PlaybackNotification alloc] initWithEventDispatcher:_eventDispatcher
                                                   artworkLoader:_artworkLoader];
  }
  // Future: Add more notification types here
  // else if ([type isEqualToString:@"recording"]) {
  //   return [[RecordingNotification alloc] initWithEventDispatcher:_eventDispatcher];
  // }

  return nil;
}

@end
