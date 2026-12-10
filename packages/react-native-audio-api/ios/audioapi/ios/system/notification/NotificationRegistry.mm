#import <audioapi/ios/AudioAPIModule.h>
#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/notification/ArtworkLoader.h>
#import <audioapi/ios/system/notification/NotificationQueueAssertions.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>
#import <audioapi/ios/system/notification/PlaybackNotification.h>

@implementation NotificationRegistry {
  NSMutableDictionary<NSString *, id<BaseNotification>> *_notifications;
  ArtworkLoader *_artworkLoader;
}

- (instancetype)initWithAudioAPIModule:(AudioAPIModule *)audioAPIModule
{
  if (self = [super init]) {
    self.audioAPIModule = audioAPIModule;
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

- (void)isNotificationActiveWithKey:(NSString *)key completion:(void (^)(BOOL isActive))completion
{
  dispatch_async(dispatch_get_main_queue(), ^{
    id<BaseNotification> notification = self->_notifications[key];
    completion(notification != nil && [notification isActive]);
  });
}

- (void)cleanup
{
  // Synchronous, so teardown cannot race work already queued.
  if ([NSThread isMainThread]) {
    [self cleanupOnMainQueue];
  } else {
    dispatch_sync(dispatch_get_main_queue(), ^{ [self cleanupOnMainQueue]; });
  }

  [_artworkLoader cleanup];
}

#pragma mark - Private Methods

- (NSError *)showNotificationOnMainQueueWithType:(NSString *)type
                                             key:(NSString *)key
                                         options:(NSDictionary *)options
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  if (!key) {
    return [AudioAPIError notificationKeyMissing];
  }

  id<BaseNotification> notification = _notifications[key];

  if (!notification) {
    // iOS needs no recording notification: the `audio` background mode keeps a recording alive
    // and the system shows its own indicator, so cross-platform callers get a no-op.
    if ([type isEqualToString:@"recording"]) {
      return nil;
    }

    if (!type) {
      return [AudioAPIError notificationTypeMissing:key];
    }

    notification = [self createNotificationForType:type];

    if (!notification) {
      return [AudioAPIError notificationTypeUnknown:type];
    }

    _notifications[key] = notification;
  }

  return [notification showWithOptions:options] ? nil : [AudioAPIError notificationShowFailed:key];
}

- (NSError *)hideNotificationOnMainQueueWithKey:(NSString *)key
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  id<BaseNotification> notification = _notifications[key];

  // Nothing to hide: never shown, already hidden, or a recording notification (a no-op on iOS).
  if (!notification) {
    return nil;
  }

  return [notification hide] ? nil : [AudioAPIError notificationHideFailed:key];
}

- (void)cleanupOnMainQueue
{
  AUDIOAPI_ASSERT_ON_QUEUE(dispatch_get_main_queue());

  for (id<BaseNotification> notification in [_notifications allValues]) {
    [notification cleanup];
  }

  [_notifications removeAllObjects];
}

- (id<BaseNotification>)createNotificationForType:(NSString *)type
{
  if ([type isEqualToString:@"playback"]) {
    return [[PlaybackNotification alloc] initWithAudioAPIModule:self.audioAPIModule
                                                  artworkLoader:_artworkLoader];
  }
  // Future: Add more notification types here
  // else if ([type isEqualToString:@"recording"]) {
  //   return [[RecordingNotification alloc] initWithAudioAPIModule:self.audioAPIModule];
  // }

  return nil;
}

@end
