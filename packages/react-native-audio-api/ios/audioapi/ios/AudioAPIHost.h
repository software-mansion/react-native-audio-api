#pragma once

#import <Foundation/Foundation.h>

#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/jsi/IJsThreadInvoker.h>
#include <jsi/jsi.h>

#include <memory>

@class AudioEngine;
@class AudioSessionManager;
@class NotificationRegistry;
@class SystemNotificationManager;

/// @brief The audio API's iOS side, whatever host installs it into JS: React Native's
/// `AudioAPIModule`, or a nitro-ui module.
///
/// Owns the engine, the audio session, the system and media notifications, and the event registry
/// that carries their events to JS. Imports nothing from React Native: a host hands it a JS-thread
/// invoker and a runtime.
@interface AudioAPIHost : NSObject

@property (nonatomic, strong, readonly) AudioEngine *audioEngine;
@property (nonatomic, strong, readonly) AudioSessionManager *audioSessionManager;
@property (nonatomic, strong, readonly) SystemNotificationManager *notificationManager;
@property (nonatomic, strong, readonly) NotificationRegistry *notificationRegistry;

- (instancetype)initWithJsInvoker:(std::shared_ptr<audioapi::IJsThreadInvoker>)jsInvoker
    NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// @brief Installs the JSI bindings into @p runtime. JS thread only.
- (void)installIntoRuntime:(facebook::jsi::Runtime &)runtime;

/// @brief Sends a system event (interruption, volume change, notification action, ...) to every
/// JS listener of @p event. Callable from any thread; dropped after `cleanup`.
- (void)dispatchEvent:(audioapi::AudioEvent)event payload:(audioapi::AudioEventPayload)payload;

/// @brief What the engine and the session do once the app deactivated a session it manages.
- (void)handleSessionDeactivation;

/// @brief Stops the engine, notifications and session management, and drops later events.
- (void)cleanup;

@end
