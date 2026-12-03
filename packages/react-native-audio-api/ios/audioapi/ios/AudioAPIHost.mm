#import <audioapi/ios/AudioAPIHost.h>

#import <audioapi/AudioAPIModuleInstaller.h>
#import <audioapi/events/AudioEventHandlerRegistry.h>
#import <audioapi/ios/system/AudioEngine.h>
#import <audioapi/ios/system/AudioSessionManager.h>
#import <audioapi/ios/system/SystemNotificationManager.h>
#import <audioapi/ios/system/notification/NotificationRegistry.h>

#include <memory>
#include <utility>

using namespace audioapi;

@implementation AudioAPIHost {
  std::shared_ptr<IJsThreadInvoker> _jsInvoker;
  std::shared_ptr<AudioEventHandlerRegistry> _eventRegistry;
}

- (instancetype)initWithJsInvoker:(std::shared_ptr<IJsThreadInvoker>)jsInvoker
{
  if (self = [super init]) {
    _jsInvoker = std::move(jsInvoker);
    _eventRegistry = std::make_shared<AudioEventHandlerRegistry>(_jsInvoker);
    _audioSessionManager = [[AudioSessionManager alloc] init];
    _audioEngine = [[AudioEngine alloc] init];
    _notificationManager = [[SystemNotificationManager alloc] initWithAudioAPIHost:self];
    _notificationRegistry = [[NotificationRegistry alloc] initWithAudioAPIHost:self];
  }
  return self;
}

- (void)installIntoRuntime:(facebook::jsi::Runtime &)runtime
{
  AudioAPIModuleInstaller::injectJSIBindings(&runtime, _jsInvoker, _eventRegistry);
}

- (void)dispatchEvent:(AudioEvent)event payload:(AudioEventPayload)payload
{
  if (_eventRegistry == nullptr) {
    return;
  }
  _eventRegistry->dispatchEvent(event, kBroadcastListenerId, std::move(payload));
}

- (void)handleSessionDeactivation
{
  [_audioSessionManager markInactive];
  [_audioEngine onSessionDeactivated];
}

- (void)cleanup
{
  [_audioEngine cleanup];
  [_notificationManager cleanup];
  [_audioSessionManager cleanup];
  [_notificationRegistry cleanup];
  _eventRegistry = nullptr;
}

@end
