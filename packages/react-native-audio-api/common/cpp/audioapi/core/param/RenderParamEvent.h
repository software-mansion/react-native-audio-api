#pragma once

#include <audioapi/core/param/ParamEvent.h>

#include <audioapi/core/param/ParamEventType.h>
#include <functional>
#include <utility>

namespace audioapi {

/// @brief A RenderParamEvent extends ParamEvent with additional properties and a value calculation
/// function that can compute the parameter value at any time during the event's active period
/// based on its type and the current state of the queue.
class RenderParamEvent : public ParamEvent {
 public:
  RenderParamEvent() = default;
  ~RenderParamEvent() = default;

  explicit RenderParamEvent(
      double startTime,
      double endTime,
      float startValue,
      float endValue,
      std::function<float(double, double, float, float, double)> &&calculateValue,
      ParamEventType type,
      float target = 0.0f,
      double timeConstant = 0.0)
      : ParamEvent(type, startTime, endTime),
        target_(target),
        calculateValue_(std::move(calculateValue)),
        startValue_(startValue),
        endValue_(endValue),
        timeConstant_(timeConstant) {}

  RenderParamEvent(const RenderParamEvent &) = delete;
  RenderParamEvent &operator=(const RenderParamEvent &) = delete;

  RenderParamEvent(RenderParamEvent &&other) noexcept
      : ParamEvent(std::move(other)),
        target_(other.target_),
        calculateValue_(std::move(other.calculateValue_)),
        startValue_(other.startValue_),
        endValue_(other.endValue_),
        timeConstant_(other.timeConstant_) {}

  RenderParamEvent &operator=(RenderParamEvent &&other) noexcept {
    if (this != &other) {
      ParamEvent::operator=(std::move(other));
      calculateValue_ = std::move(other.calculateValue_);
      startValue_ = other.startValue_;
      endValue_ = other.endValue_;
      target_ = other.target_;
      timeConstant_ = other.timeConstant_;
    }
    return *this;
  }

  [[nodiscard]] float getEndValue() const noexcept {
    return endValue_;
  }

  [[nodiscard]] float getStartValue() const noexcept {
    return startValue_;
  }

  [[nodiscard]] float calculateValueAtTime(double time) const {
    return calculateValue_(getStartTime(), getEndTime(), startValue_, endValue_, time);
  }

  /// What a SET_TARGET event moves towards, and how fast; unused by the other types.
  [[nodiscard]] float getTarget() const noexcept {
    return target_;
  }

  [[nodiscard]] double getTimeConstant() const noexcept {
    return timeConstant_;
  }

  void setStartValue(float startValue) noexcept {
    startValue_ = startValue;
  }

  void setEndValue(float endValue) noexcept {
    endValue_ = endValue;
  }

 private:
  // First, to fill the padding after the base class.
  float target_ = 0.0f;
  std::function<float(double, double, float, float, double)> calculateValue_;
  float startValue_ = 0.0f;
  float endValue_ = 0.0f;
  double timeConstant_ = 0.0;
};

} // namespace audioapi
