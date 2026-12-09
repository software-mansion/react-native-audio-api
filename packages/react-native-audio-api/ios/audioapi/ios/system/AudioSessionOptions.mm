#import <audioapi/ios/system/AudioSessionOptions.h>

// Bit positions from AVAudioSessionTypes.h. Using masks instead of enum case names avoids build breaks when
// earlier sdks shipped with Xcode do not see certain options
// todo: remove when most common eas xcode images will be shipped with needed xcode versions
// https://docs.expo.dev/build-reference/infrastructure/#ios-server-images
static const AVAudioSessionCategoryOptions
    RNAudioSessionCategoryOptionBluetoothHighQualityRecordingMask = 1 << 19;
static const AVAudioSessionCategoryOptions RNAudioSessionCategoryOptionFarFieldInputMask = 1 << 18;

namespace audioapi {

AVAudioSessionCategory categoryFrom(std::optional<IOSCategory> category)
{
  if (!category.has_value()) {
    return nil;
  }
  switch (*category) {
    case IOSCategory::Ambient:
      return AVAudioSessionCategoryAmbient;
    case IOSCategory::MultiRoute:
      return AVAudioSessionCategoryMultiRoute;
    case IOSCategory::PlayAndRecord:
      return AVAudioSessionCategoryPlayAndRecord;
    case IOSCategory::Playback:
      return AVAudioSessionCategoryPlayback;
    case IOSCategory::Record:
      return AVAudioSessionCategoryRecord;
    case IOSCategory::SoloAmbient:
      return AVAudioSessionCategorySoloAmbient;
  }
  return nil;
}

AVAudioSessionMode modeFrom(std::optional<IOSMode> mode)
{
  if (!mode.has_value()) {
    return nil;
  }
  switch (*mode) {
    case IOSMode::Default:
      return AVAudioSessionModeDefault;
    case IOSMode::DualRoute:
      if (@available(iOS 26.2, *)) {
        // under the hood, its only string, refer to lines at the top of the file for more info
        return (AVAudioSessionMode) @"AVAudioSessionModeDualRoute";
      }
      return AVAudioSessionModeDefault;
    case IOSMode::GameChat:
      return AVAudioSessionModeGameChat;
    case IOSMode::Measurement:
      return AVAudioSessionModeMeasurement;
    case IOSMode::MoviePlayback:
      return AVAudioSessionModeMoviePlayback;
    case IOSMode::ShortFormVideo:
      if (@available(iOS 26.0, *)) {
        // under the hood, its only string, refer to lines at the top of the file for more info
        return (AVAudioSessionMode) @"AVAudioSessionModeShortFormVideo";
      }
      return AVAudioSessionModeDefault;
    case IOSMode::SpokenAudio:
      return AVAudioSessionModeSpokenAudio;
    case IOSMode::VideoChat:
      return AVAudioSessionModeVideoChat;
    case IOSMode::VideoRecording:
      return AVAudioSessionModeVideoRecording;
    case IOSMode::VoiceChat:
      return AVAudioSessionModeVoiceChat;
    case IOSMode::VoicePrompt:
      return AVAudioSessionModeVoicePrompt;
  }
  return nil;
}

namespace {

/// 0 for an option this iOS version lacks.
AVAudioSessionCategoryOptions categoryOptionFrom(IOSOption option)
{
  switch (option) {
    case IOSOption::AllowAirPlay:
      return AVAudioSessionCategoryOptionAllowAirPlay;
    case IOSOption::AllowBluetoothA2DP:
      return AVAudioSessionCategoryOptionAllowBluetoothA2DP;
    case IOSOption::AllowBluetoothHFP:
      return AVAudioSessionCategoryOptionAllowBluetoothHFP;
    case IOSOption::BluetoothHighQualityRecording:
      if (@available(iOS 26.0, *)) {
        // not available in the european union
        return RNAudioSessionCategoryOptionBluetoothHighQualityRecordingMask;
      }
      return 0;
    case IOSOption::DefaultToSpeaker:
      return AVAudioSessionCategoryOptionDefaultToSpeaker;
    case IOSOption::DuckOthers:
      return AVAudioSessionCategoryOptionDuckOthers;
    case IOSOption::FarFieldInput:
      if (@available(iOS 26.2, *)) {
        return RNAudioSessionCategoryOptionFarFieldInputMask;
      }
      return 0;
    case IOSOption::InterruptSpokenAudioAndMixWithOthers:
      return AVAudioSessionCategoryOptionInterruptSpokenAudioAndMixWithOthers;
    case IOSOption::MixWithOthers:
      return AVAudioSessionCategoryOptionMixWithOthers;
    case IOSOption::OverrideMutedMicrophoneInterruption:
      return AVAudioSessionCategoryOptionOverrideMutedMicrophoneInterruption;
  }
  return 0;
}

} // namespace

AVAudioSessionCategoryOptions categoryOptionsFrom(const std::vector<IOSOption> &options)
{
  AVAudioSessionCategoryOptions categoryOptions = 0;
  for (IOSOption option : options) {
    categoryOptions |= categoryOptionFrom(option);
  }
  return categoryOptions;
}

} // namespace audioapi
