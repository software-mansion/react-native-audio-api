#pragma once

#import <Foundation/Foundation.h>

/// Runs @p work on the main queue and returns once it has run. Runs it in place when the caller is
/// already on the main thread, where a `dispatch_sync` to the main queue would deadlock.
static inline void RunOnMainQueueSync(dispatch_block_t work)
{
  if ([NSThread isMainThread]) {
    work();
  } else {
    dispatch_sync(dispatch_get_main_queue(), work);
  }
}
