#pragma once

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/**
 * Identifies one AVAudioEngine created by AudioEngine, without referencing the engine.
 *
 * AVFAudio can post AVAudioEngineConfigurationChangeNotification from its own queue while the
 * engine is being deallocated on another thread. Forming a weak reference to an object in that
 * state aborts the process, so a handler that needs to know which engine changed compares tokens
 * instead.
 *
 * A token is compared by identity. It is not derived from the engine's address, because a new
 * engine often reuses the address of the one just released.
 */
@interface AudioEngineToken : NSObject

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

/**
 * Creates a token and attaches it to `engine`, which keeps it alive for as long as it lives.
 */
+ (instancetype)attachToEngine:(AVAudioEngine *)engine;

/**
 * The token attached to `engine`: nil for nil and for an engine with none, such as another
 * library's. Takes no reference to `engine`, so it is safe while the engine is being deallocated.
 */
+ (nullable instancetype)tokenForEngine:(__unsafe_unretained AVAudioEngine *_Nullable)engine;

@end

NS_ASSUME_NONNULL_END
