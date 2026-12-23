#import <HybridAudioSystem.hpp>

#import <audioapi/ios/system/AudioAPIError.h>
#import <audioapi/ios/system/AudioSystem.h>

#include <exception>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace margelo::nitro::nitroaudioapi {

namespace {

NSString *toNSString(const std::string &value)
{
  return [NSString stringWithUTF8String:value.c_str()];
}

/// `registerModule.ts` reads the code back from the message.
std::exception_ptr toException(NSError *failure)
{
  NSString *code = [AudioAPIError codeOf:failure];
  NSString *message =
      [NSString stringWithFormat:@"<%@>%@</%@>", code, [AudioAPIError messageOf:failure], code];
  return std::make_exception_ptr(std::runtime_error(message.UTF8String));
}

AudioSystemCompletion settling(const Promise<void> &pending)
{
  Promise<void> promise = pending;
  return ^(NSError *failure) {
    if (failure == nil) {
      promise.resolve();
    } else {
      promise.reject(toException(failure));
    }
  };
}

void settle(const Promise<std::string> &promise, AudioPermissionStatus status, NSError *failure)
{
  if (failure == nil) {
    promise.resolve(std::string(status.UTF8String));
  } else {
    promise.reject(toException(failure));
  }
}

std::vector<AudioDeviceInfo> toDevices(NSArray<NSDictionary *> *devices)
{
  std::vector<AudioDeviceInfo> result;
  for (NSDictionary *device in devices) {
    result.emplace_back(
        [device[@"id"] UTF8String], [device[@"name"] UTF8String], [device[@"category"] UTF8String]);
  }
  return result;
}

id toFoundation(const std::variant<bool, std::string, double> &option)
{
  return std::visit(
      [](const auto &value) -> id {
        if constexpr (std::is_same_v<std::decay_t<decltype(value)>, std::string>) {
          return toNSString(value);
        } else {
          return @(value);
        }
      },
      option);
}

} // namespace

double HybridAudioSystem::getDevicePreferredSampleRate()
{
  return [AudioSystem devicePreferredSampleRate].doubleValue;
}

bool HybridAudioSystem::isFfmpegEnabled()
{
#if RN_AUDIO_API_FFMPEG_ENABLED
  return true;
#else
  return false;
#endif
}

Promise<void> HybridAudioSystem::setAudioSessionActivity(bool enabled)
{
  auto promise = Promise<void>::pending();
  [AudioSystem setSessionActivity:enabled completion:settling(promise)];
  return promise;
}

void HybridAudioSystem::setSystemOptions(
    const IOSSessionOptions &ios,
    const AndroidSessionOptions & /*android*/)
{
  NSMutableArray<NSString *> *options = [NSMutableArray array];
  for (const auto &option : ios.options.value_or(std::vector<std::string>{})) {
    [options addObject:toNSString(option)];
  }
  [AudioSystem setSessionCategory:toNSString(ios.category.value_or(""))
                             mode:toNSString(ios.mode.value_or(""))
                          options:options
                     allowHaptics:ios.allowHaptics.value_or(false)
       notifyOthersOnDeactivation:ios.notifyOthersOnDeactivation.value_or(true)];
}

void HybridAudioSystem::disableSessionManagement()
{
  [AudioSystem disableSessionManagement];
}

void HybridAudioSystem::observeAudioInterruptions(const std::string & /*focusType*/, bool enabled)
{
  [AudioSystem observeAudioInterruptions:enabled];
}

void HybridAudioSystem::observeRecordingInterruptions(bool enabled)
{
  [AudioSystem observeRecordingInterruptions:enabled];
}

bool HybridAudioSystem::isRecordingInterrupted()
{
  return [AudioSystem isRecordingInterrupted];
}

void HybridAudioSystem::activelyReclaimSession(bool enabled)
{
  [AudioSystem activelyReclaimSession:enabled];
}

void HybridAudioSystem::observeVolumeChanges(bool enabled)
{
  [AudioSystem observeVolumeChanges:enabled];
}

double HybridAudioSystem::getSystemVolume()
{
  return [AudioSystem systemVolume].doubleValue;
}

Promise<std::string> HybridAudioSystem::requestRecordingPermissions()
{
  auto promise = Promise<std::string>::pending();
  [AudioSystem requestRecordingPermissions:^(AudioPermissionStatus status, NSError *failure) {
    settle(promise, status, failure);
  }];
  return promise;
}

Promise<std::string> HybridAudioSystem::checkRecordingPermissions()
{
  auto promise = Promise<std::string>::pending();
  NSError *failure = nil;
  AudioPermissionStatus status = [AudioSystem checkRecordingPermissions:&failure];
  settle(promise, status, failure);
  return promise;
}

Promise<std::string> HybridAudioSystem::requestNotificationPermissions()
{
  return checkNotificationPermissions();
}

Promise<std::string> HybridAudioSystem::checkNotificationPermissions()
{
  return Promise<std::string>::resolved([AudioSystem notificationPermissionStatus].UTF8String);
}

Promise<AudioDevicesInfo> HybridAudioSystem::getDevicesInfo()
{
  auto promise = Promise<AudioDevicesInfo>::pending();
  [AudioSystem getDevicesInfo:^(NSDictionary *info) {
    promise.resolve(AudioDevicesInfo(
        toDevices(info[@"availableInputs"]),
        toDevices(info[@"availableOutputs"]),
        toDevices(info[@"currentInputs"]),
        toDevices(info[@"currentOutputs"])));
  }];
  return promise;
}

Promise<void> HybridAudioSystem::setInputDevice(const std::optional<std::string> &deviceId)
{
  auto promise = Promise<void>::pending();
  [AudioSystem setInputDevice:deviceId.has_value() ? toNSString(*deviceId) : nil
                   completion:settling(promise)];
  return promise;
}

/// Android-only: iOS routes communication through the audio session, so the request is accepted
/// and ignored.
Promise<void> HybridAudioSystem::setCommunicationDevice(const std::string & /*device*/)
{
  return Promise<void>::resolved();
}

Promise<std::optional<AudioDeviceInfo>> HybridAudioSystem::getCommunicationDevice()
{
  return Promise<std::optional<AudioDeviceInfo>>::resolved(std::nullopt);
}

Promise<void> HybridAudioSystem::showNotification(
    const std::string &type,
    const std::string &key,
    const std::unordered_map<std::string, std::variant<bool, std::string, double>> &options)
{
  NSMutableDictionary *dictionary = [NSMutableDictionary dictionaryWithCapacity:options.size()];
  for (const auto &[name, option] : options) {
    dictionary[toNSString(name)] = toFoundation(option);
  }
  auto promise = Promise<void>::pending();
  [AudioSystem showNotificationWithType:toNSString(type)
                                    key:toNSString(key)
                                options:dictionary
                             completion:settling(promise)];
  return promise;
}

Promise<void> HybridAudioSystem::hideNotification(const std::string &key)
{
  auto promise = Promise<void>::pending();
  [AudioSystem hideNotificationWithKey:toNSString(key) completion:settling(promise)];
  return promise;
}

} // namespace margelo::nitro::nitroaudioapi
