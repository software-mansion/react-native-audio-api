#pragma once

#import <audioapi/ios/system/AudioSessionManager.h>

NS_ASSUME_NONNULL_BEGIN

/// For tests only: fakes and instances other than the shared one.
@interface AudioSessionManager (Testing)

/// A new manager, not the shared one. Fakes override this instead of `init`.
- (instancetype)initForTesting;

/// Makes @p instance the shared manager, also when `sharedInstance` has already created one; nil
/// clears it.
+ (void)setSharedInstanceForTesting:(nullable AudioSessionManager *)instance;

@end

NS_ASSUME_NONNULL_END
