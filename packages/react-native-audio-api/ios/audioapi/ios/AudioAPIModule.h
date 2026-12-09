#import <React/RCTInvalidating.h>

#ifdef RCT_NEW_ARCH_ENABLED
#import <React/RCTCallInvokerModule.h>
#import <rnaudioapi/rnaudioapi.h>
#else // RCT_NEW_ARCH_ENABLED
#import <React/RCTBridgeModule.h>
#endif // RCT_NEW_ARCH_ENABLED

@interface AudioAPIModule : NSObject
#ifdef RCT_NEW_ARCH_ENABLED
                            <NativeAudioAPIModuleSpec, RCTCallInvokerModule, RCTInvalidating>
#else
                            <RCTBridgeModule, RCTInvalidating>
#endif // RCT_NEW_ARCH_ENABLED

@end
