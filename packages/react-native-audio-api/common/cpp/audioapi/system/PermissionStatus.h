#pragma once

#include <cstdint>

namespace audioapi {

/// The recording permission as iOS's `AudioSessionManager` reports it; JS gets its name.
enum class PermissionStatus : uint8_t { Undetermined, Denied, Granted };

} // namespace audioapi
