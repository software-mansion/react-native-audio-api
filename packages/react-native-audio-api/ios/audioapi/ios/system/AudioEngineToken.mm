#import <audioapi/ios/system/AudioEngineToken.h>

#import <objc/runtime.h>

static const void *const kAudioEngineTokenKey = &kAudioEngineTokenKey;

@implementation AudioEngineToken

- (instancetype)initPrivate
{
  return [super init];
}

+ (instancetype)attachToEngine:(AVAudioEngine *)engine
{
  AudioEngineToken *token = [[AudioEngineToken alloc] initPrivate];
  objc_setAssociatedObject(engine, kAudioEngineTokenKey, token, OBJC_ASSOCIATION_RETAIN);
  return token;
}

+ (nullable instancetype)tokenForEngine:(__unsafe_unretained AVAudioEngine *_Nullable)engine
{
  return engine == nil ? nil : objc_getAssociatedObject(engine, kAudioEngineTokenKey);
}

@end
