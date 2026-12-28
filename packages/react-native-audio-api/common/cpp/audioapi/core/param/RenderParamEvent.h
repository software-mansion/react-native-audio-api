#pragma once

#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/param/ParamEvent.h>
#include <audioapi/core/param/ParamEventType.h>
#include <audioapi/dsp/AudioUtils.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <span>
#include <utility>

namespace audioapi {

inline double linearRampAt(double startValue, double endValue, double progress) {
  return startValue + (endValue - startValue) * progress;
}

inline double exponentialRampAt(double startValue, double endValue, double progress) {
  return startValue * std::pow(endValue / startValue, progress);
}

/// How far a setTargetAtTime curve still is from its target.
inline double
distanceToTarget(double startValue, double target, double elapsed, double timeConstant) {
  return (startValue - target) * std::exp(-elapsed / timeConstant);
}

/// @param position In points of the curve; past either end, the value is that of the end.
inline float valueCurveAt(std::span<const float> curve, double position) {
  const size_t lastPoint = curve.size() - 1;
  const double clamped = std::clamp(position, 0.0, static_cast<double>(lastPoint));
  const auto point = static_cast<size_t>(clamped);
  return dsp::linearInterpolate(
      curve[point],
      curve[std::min(point + 1, lastPoint)],
      static_cast<float>(clamped - static_cast<double>(point)));
}

/// @brief A ParamEvent with the values it moves between, which can compute the parameter value at
/// any time during its active period.
class RenderParamEvent : public ParamEvent {
 public:
  RenderParamEvent() = default;
  ~RenderParamEvent() = default;

  RenderParamEvent(const RenderParamEvent &) = delete;
  RenderParamEvent &operator=(const RenderParamEvent &) = delete;
  RenderParamEvent(RenderParamEvent &&) noexcept = default;
  RenderParamEvent &operator=(RenderParamEvent &&) noexcept = default;

  // The start value, and for ramps the start time, depend on the event before: the queue fills them
  // in when it takes the event.

  static RenderParamEvent setValue(float value, double startTime) {
    return RenderParamEvent(ParamEventType::SET_VALUE, startTime, startTime, value, value);
  }

  static RenderParamEvent linearRamp(float value, double endTime) {
    return RenderParamEvent(ParamEventType::LINEAR_RAMP, 0.0, endTime, 0.0f, value);
  }

  static RenderParamEvent exponentialRamp(float value, double endTime) {
    return RenderParamEvent(ParamEventType::EXPONENTIAL_RAMP, 0.0, endTime, 0.0f, value);
  }

  static RenderParamEvent setTarget(float target, double startTime, double timeConstant) {
    // It has no end of its own, so the end time and value mean nothing until another event follows.
    return RenderParamEvent(
        ParamEventType::SET_TARGET, startTime, startTime, 0.0f, 0.0f, target, timeConstant);
  }

  static RenderParamEvent
  valueCurve(std::shared_ptr<AudioArray> curve, double startTime, double duration) {
    const float endValue = std::as_const(*curve).span().back();
    return RenderParamEvent(startTime, startTime + duration, endValue, std::move(curve));
  }

  [[nodiscard]] float getEndValue() const noexcept {
    return endValue_;
  }

  [[nodiscard]] float getStartValue() const noexcept {
    return startValue_;
  }

  /// What a SET_TARGET event moves towards, and how fast; unused by the other types.
  [[nodiscard]] float getTarget() const noexcept {
    return target_;
  }

  [[nodiscard]] double getTimeConstant() const noexcept {
    return timeConstant_;
  }

  /// @note SET_VALUE_CURVE events only.
  [[nodiscard]] std::span<const float> getCurve() const noexcept {
    return std::as_const(*curve_).span();
  }

  void setStartValue(float startValue) noexcept {
    startValue_ = startValue;
  }

  void setEndValue(float endValue) noexcept {
    endValue_ = endValue;
  }

  [[nodiscard]] float calculateValueAtTime(double time) const {
    const double elapsed = time - getStartTime();
    const double duration = getEndTime() - getStartTime();

    switch (getType()) {
      case ParamEventType::SET_VALUE:
        return endValue_;

      case ParamEventType::LINEAR_RAMP:
        if (duration <= 0) {
          return endValue_;
        }
        return static_cast<float>(linearRampAt(startValue_, endValue_, elapsed / duration));

      case ParamEventType::EXPONENTIAL_RAMP:
        if (startValue_ * endValue_ < 0 || startValue_ == 0) {
          return startValue_;
        }
        if (duration <= 0) {
          return endValue_;
        }
        return static_cast<float>(exponentialRampAt(startValue_, endValue_, elapsed / duration));

      case ParamEventType::SET_TARGET:
        if (timeConstant_ == 0) {
          return target_;
        }
        return static_cast<float>(
            target_ + distanceToTarget(startValue_, target_, elapsed, timeConstant_));

      case ParamEventType::SET_VALUE_CURVE:
        if (duration <= 0) {
          return endValue_;
        }
        return valueCurveAt(
            getCurve(), static_cast<double>(getCurve().size() - 1) / duration * elapsed);
    }
    return endValue_;
  }

 private:
  float startValue_ = 0.0f;
  float endValue_ = 0.0f;
  float target_ = 0.0f;
  double timeConstant_ = 0.0;
  std::shared_ptr<AudioArray> curve_;

  explicit RenderParamEvent(
      ParamEventType type,
      double startTime,
      double endTime,
      float startValue,
      float endValue,
      float target = 0.0f,
      double timeConstant = 0.0)
      : ParamEvent(type, startTime, endTime),
        startValue_(startValue),
        endValue_(endValue),
        target_(target),
        timeConstant_(timeConstant) {}

  /// @brief A SET_VALUE_CURVE event.
  explicit RenderParamEvent(
      double startTime,
      double endTime,
      float endValue,
      std::shared_ptr<AudioArray> curve)
      : ParamEvent(ParamEventType::SET_VALUE_CURVE, startTime, endTime),
        endValue_(endValue),
        curve_(std::move(curve)) {}
};

} // namespace audioapi
