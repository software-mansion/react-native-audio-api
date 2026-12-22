#pragma once

#import <audioapi/ios/system/AudioEngine.h>

NS_ASSUME_NONNULL_BEGIN

/// For tests only: fakes and instances other than the shared one.
@interface AudioEngine (Testing)

/// A new engine, not the shared one. Fakes override this instead of `init`.
- (instancetype)initForTesting;

/// Makes @p instance the shared engine, also when `sharedInstance` has already created one; nil
/// clears it.
+ (void)setSharedInstanceForTesting:(nullable AudioEngine *)instance;

@end

NS_ASSUME_NONNULL_END
