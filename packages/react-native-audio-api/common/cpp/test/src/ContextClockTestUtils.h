#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/utils/Constants.h>

#include <atomic>
#include <cmath>
#include <cstddef>

namespace audioapi::test {

namespace detail {
/// Reaches the context's protected clock without changing production code: naming the member
/// through a derived class is allowed, and the resulting member pointer applies to any context.
struct ContextClockAccess : BaseAudioContext {
  static auto clock() {
    return &ContextClockAccess::currentSampleFrame_;
  }
};
} // namespace detail

/// Moves `context`'s clock to the sample frame nearest `time`, as if it had rendered up to there,
/// and returns it. Render code reads the time from its context, so this is how a test renders at
/// a given time.
inline BaseAudioContext &contextAt(BaseAudioContext &context, double time) {
  const auto frame = static_cast<std::size_t>(std::llround(time * context.getSampleRate()));
  (context.*detail::ContextClockAccess::clock()).store(frame, std::memory_order_release);
  return context;
}

} // namespace audioapi::test
