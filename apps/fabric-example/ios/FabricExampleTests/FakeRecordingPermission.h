#pragma once

#import <XCTest/XCTest.h>
#import <objc/runtime.h>

#import <audioapi/ios/system/AudioPermissions.h>

/// Makes `AudioPermissions` report @p status until @p testCase ends, whichever system API the
/// device would ask. A later call in the same test wins.
static inline void FakeRecordingPermission(XCTestCase *testCase, AudioPermissionStatus status)
{
  Method method =
      class_getClassMethod([AudioPermissions class], @selector(checkRecordingPermissions:));
  IMP fake = imp_implementationWithBlock(
      ^AudioPermissionStatus(id permissions, NSError **error) { return status; });
  IMP original = method_setImplementation(method, fake);
  [testCase addTeardownBlock:^{ method_setImplementation(method, original); }];
}
