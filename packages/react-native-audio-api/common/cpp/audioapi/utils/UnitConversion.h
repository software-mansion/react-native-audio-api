#pragma once

namespace audioapi {

inline constexpr double MS_IN_SECOND = 1000.0;

constexpr double millisecondsToSeconds(double milliseconds) {
  return milliseconds / MS_IN_SECOND;
}

} // namespace audioapi
