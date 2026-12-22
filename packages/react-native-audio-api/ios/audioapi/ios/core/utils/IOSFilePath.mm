#import <Foundation/Foundation.h>

#include <audioapi/ios/core/utils/IOSFilePath.h>
#define LOG_MODULE IOSFilePath
#include <audioapi/encoding/AudioFileProperties.h>
#import <audioapi/ios/utils/Log.h>

#include <memory>
#include <string>

namespace audioapi::ios::encoding {

namespace {

NSSearchPathDirectory getDirectory(
    const std::shared_ptr<audioapi::encoding::AudioFileProperties> &properties)
{
  switch (properties->path.directory) {
    case audioapi::encoding::AudioFileProperties::FileDirectory::Document:
      return NSDocumentDirectory;

    case audioapi::encoding::AudioFileProperties::FileDirectory::Cache:
    default:
      return NSCachesDirectory;
  }
}

NSURL *getFileURL(
    const std::shared_ptr<audioapi::encoding::AudioFileProperties> &properties,
    const std::string &fileName)
{
  NSError *error = nil;

  NSSearchPathDirectory directory = getDirectory(properties);
  NSString *subDirectory = [NSString stringWithUTF8String:properties->path.subDirectory.c_str()];

  NSURL *baseURL = [[[NSFileManager defaultManager] URLsForDirectory:directory
                                                           inDomains:NSUserDomainMask] firstObject];
  NSURL *directoryURL = [baseURL URLByAppendingPathComponent:subDirectory isDirectory:YES];

  [[NSFileManager defaultManager] createDirectoryAtURL:directoryURL
                           withIntermediateDirectories:YES
                                            attributes:nil
                                                 error:&error];

  if (error != nil) {
    AUDIO_LOG_WARNING(
        "Error creating directory for audio recordings: %{public}@", [error debugDescription]);
    directoryURL = baseURL;
  }

  return
      [directoryURL URLByAppendingPathComponent:[NSString stringWithUTF8String:fileName.c_str()]];
}

} // namespace

ResolveFilePathResult resolveFilePath(
    const std::shared_ptr<audioapi::encoding::AudioFileProperties> &properties,
    const std::string &fileName)
{
  @autoreleasepool {
    NSURL *fileURL = getFileURL(properties, fileName);
    if (fileURL == nil) {
      return Err("Could not resolve an output path for the recording");
    }

    NSString *path = [fileURL path];
    if (path == nil) {
      return Err(
          std::string("Output URL has no file path: ") + [[fileURL absoluteString] UTF8String]);
    }

    return Ok(std::string([path UTF8String]));
  }
}

} // namespace audioapi::ios::encoding
