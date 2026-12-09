#pragma once

#import <AVFoundation/AVFoundation.h>

#include <audioapi/system/SystemTypes.h>

#include <optional>
#include <vector>

/// The `AVAudioSession` values of the JS session options.
namespace audioapi {

/// @return nil for no category, as `AVAudioSession` has none to name it.
AVAudioSessionCategory categoryFrom(std::optional<IOSCategory> category);

/// @return nil for no mode; the default mode for one this iOS version lacks.
AVAudioSessionMode modeFrom(std::optional<IOSMode> mode);

/// Leaves out the options this iOS version lacks.
AVAudioSessionCategoryOptions categoryOptionsFrom(const std::vector<IOSOption> &options);

} // namespace audioapi
