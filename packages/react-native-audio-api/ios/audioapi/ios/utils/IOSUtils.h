#pragma once

#import <Foundation/Foundation.h>

#include <string>

namespace audioapi {

/// @return An empty string for nil.
inline std::string toStdString(NSString *string)
{
  return string == nil ? std::string() : std::string(string.UTF8String);
}

inline NSString *toNSString(const std::string &string)
{
  return [NSString stringWithUTF8String:string.c_str()];
}

/// Runs @p work on the main thread and waits for it; inline when already there.
inline void runOnMainThread(dispatch_block_t work)
{
  if ([NSThread isMainThread]) {
    work();
  } else {
    dispatch_sync(dispatch_get_main_queue(), work);
  }
}

} // namespace audioapi
