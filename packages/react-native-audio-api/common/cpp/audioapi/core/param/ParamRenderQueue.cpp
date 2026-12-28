#include <audioapi/core/param/ParamEventType.h>
#include <audioapi/core/param/ParamQueueBase.hpp>
#include <audioapi/core/param/ParamRenderQueue.h>
#include <audioapi/core/param/RenderParamEvent.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace audioapi {

double ParamRenderQueue::snapToSampleFrameTime(double time) const {
  return std::round(time * sampleRate_) / sampleRate_;
}

std::optional<float> ParamRenderQueue::computeValueAtTime(double time) {
  while (
      !eventQueue_.isEmpty() &&
      (!currentEvent_ || snapToSampleFrameTime(eventQueue_.peekFront().getStartTime()) <= time)) {
    RenderParamEvent next;
    eventQueue_.pop(next);
    currentEvent_ = std::move(next);
  }

  if (!currentEvent_) {
    return std::nullopt;
  }

  const RenderParamEvent &event = *currentEvent_;
  if (time < snapToSampleFrameTime(event.getStartTime())) {
    return event.getStartValue();
  }

  if (!event.isSetTarget() && time >= effectiveEndTime(event)) {
    return event.getEndValue();
  }

  // The snapped start can be before the exact one, where the curve has no value yet.
  return event.calculateValueAtTime(std::max(time, event.getStartTime()));
}

double ParamRenderQueue::effectiveEndTime(const RenderParamEvent &event) const {
  // Ramps stay active until their scheduled end so sub-frame intervals still
  // interpolate; other finite events end on their snapped boundary.
  return event.isRampType() ? event.getEndTime() : snapToSampleFrameTime(event.getEndTime());
}

bool ParamRenderQueue::isSettledBetween(double startTime, double endTime) const {
  if (!eventQueue_.isEmpty()) {
    // Without a current event the front is promoted at once, whatever its start time.
    if (!currentEvent_ || snapToSampleFrameTime(eventQueue_.peekFront().getStartTime()) < endTime) {
      return false;
    }
  }
  if (!currentEvent_) {
    return true;
  }

  const RenderParamEvent &event = *currentEvent_;
  bool holdsStartValue = endTime <= snapToSampleFrameTime(event.getStartTime());
  bool holdsEndValue = !event.isSetTarget() && startTime >= effectiveEndTime(event);
  return holdsStartValue || holdsEndValue;
}

bool ParamRenderQueue::renderCurve(size_t firstFrame, std::span<float> output) const {
  if (!currentEvent_ || output.empty()) {
    return false;
  }
  const RenderParamEvent &event = *currentEvent_;
  if (!event.isSetTarget() && !event.isRampType() && !event.isValueCurve()) {
    return false;
  }
  const double firstTime = static_cast<double>(firstFrame) / sampleRate_;
  const double lastTime = static_cast<double>(firstFrame + output.size() - 1) / sampleRate_;
  const bool nextEventStartsInBlock = !eventQueue_.isEmpty() &&
      snapToSampleFrameTime(eventQueue_.peekFront().getStartTime()) <= lastTime;
  const bool startsLater = firstTime < event.getStartTime();
  // setTargetAtTime runs until the next event.
  const bool endsInBlock = !event.isSetTarget() && lastTime >= effectiveEndTime(event);
  if (startsLater || endsInBlock || nextEventStartsInBlock) {
    return false;
  }

  const double elapsed = firstTime - event.getStartTime();

  if (event.isValueCurve()) {
    const auto curve = event.getCurve();
    const double pointsPerSecond =
        static_cast<double>(curve.size() - 1) / (event.getEndTime() - event.getStartTime());
    const double position = elapsed * pointsPerSecond;
    const double pointsPerFrame = pointsPerSecond / sampleRate_;
    for (size_t i = 0; i < output.size(); ++i) {
      output[i] = valueCurveAt(curve, position + static_cast<double>(i) * pointsPerFrame);
    }
    return true;
  }

  const float startValue = event.getStartValue();

  if (event.isSetTarget()) {
    const float target = event.getTarget();
    const double timeConstant = event.getTimeConstant();
    if (timeConstant == 0.0) {
      return false;
    }
    // v(t) = target + distance(t), where distance(t) = (start - target) * e^(-t / timeConstant).
    // Since e^(a + b) = e^a * e^b, one frame later the distance is
    // distance(t + 1 / sampleRate) = distance(t) * e^(-1 / (timeConstant * sampleRate)),
    // so every frame multiplies it by the same ratio.
    const double ratio = std::exp(-1.0 / (timeConstant * sampleRate_));
    double distance = distanceToTarget(startValue, target, elapsed, timeConstant);
    for (float &sample : output) {
      sample = static_cast<float>(target + distance);
      distance *= ratio;
    }
    return true;
  }

  const float endValue = event.getEndValue();
  const double duration = event.getEndTime() - event.getStartTime();
  const double progress = elapsed / duration;
  const double progressPerFrame = 1.0 / (duration * sampleRate_);

  if (event.getType() == ParamEventType::LINEAR_RAMP) {
    for (size_t i = 0; i < output.size(); ++i) {
      output[i] = static_cast<float>(
          linearRampAt(startValue, endValue, progress + static_cast<double>(i) * progressPerFrame));
    }
    return true;
  }

  if (startValue * endValue <= 0) {
    return false;
  }
  // Equal time steps multiply the value by an equal ratio. Restarting from the exact value every
  // quantum keeps the rounding of the products negligible.
  const double ratio = std::pow(static_cast<double>(endValue) / startValue, progressPerFrame);
  double value = exponentialRampAt(startValue, endValue, progress);
  for (float &sample : output) {
    sample = static_cast<float>(value);
    value *= ratio;
  }
  return true;
}

bool ParamRenderQueue::push(RenderParamEvent &&event) {
  resolveEventValues(event);
  return ParamQueueBase::push(std::move(event));
}

void ParamRenderQueue::resolveEventValues(RenderParamEvent &event) {
  auto it = eventQueue_.upperBound(event.getAutomationTime());

  if (it != eventQueue_.begin()) {
    // Case 1: there is a preceding event in the queue
    auto predIt = std::prev(it);

    // if the new event is a ramp resolve its startTime and startValue from the predecessor event
    if (event.isRampType()) {
      event.setStartTime(predIt->getEndTime());
    }
    event.setStartValue(getValueOfPreviousEventAt(*predIt, event.getStartTime()));

    // If the predecessor is a setTarget event, adjust its endTime and endValue to connect to the new event
    if (predIt->isSetTarget()) {
      float newEndValue = getValueOfPreviousEventAt(*predIt, event.getStartTime());
      auto node = eventQueue_.extract(predIt);
      node.value().setEndTime(event.getStartTime());
      node.value().setEndValue(newEndValue);
      eventQueue_.insert(it, std::move(node));
    }
  } else if (currentEvent_) {
    // Case 2: no preceding event in queue, but currentEvent_ exists

    // if the new event is a ramp resolve its startTime and startValue from the predecessor event
    if (event.isRampType()) {
      event.setStartTime(currentEvent_->getEndTime());
    }
    event.setStartValue(getValueOfPreviousEventAt(*currentEvent_, event.getStartTime()));

    // If the predecessor is a setTarget event, adjust its endTime and endValue to connect to the new event
    if (currentEvent_->isSetTarget()) {
      currentEvent_->setEndValue(getValueOfPreviousEventAt(*currentEvent_, event.getStartTime()));
      currentEvent_->setEndTime(event.getStartTime());
    }
  } else {
    // Case 3: no predecessor at all — fall back to default value
    event.setStartValue(defaultValue_);
  }

  // If the successor exists and is a ramp, reconnect its start to this event's end
  if (it != eventQueue_.end() && it->isRampType()) {
    auto hint = std::next(it);
    auto node = eventQueue_.extract(it);
    node.value().setStartTime(event.getEndTime());
    node.value().setStartValue(event.getEndValue());
    eventQueue_.insert(hint, std::move(node));
  }
}

float ParamRenderQueue::getValueOfPreviousEventAt(const RenderParamEvent &event, double time) {
  if (event.isSetTarget()) {
    return event.calculateValueAtTime(time);
  }
  return event.getEndValue();
}

void ParamRenderQueue::cancelScheduledValues(double cancelTime) {
  ParamQueueBase::cancelScheduledValues(cancelTime);

  // An event may already have been promoted out of the queue; the erase above cannot see it
  if (currentEvent_ && currentEvent_->getAutomationTime() >= cancelTime) {
    // restore value from before currentEvent_ and discard it
    currentEvent_ =
        RenderParamEvent::setValue(currentEvent_->getStartValue(), currentEvent_->getStartTime());
  }
}

void ParamRenderQueue::truncateCurrentEventAt(double holdTime) {
  float holdValue = currentEvent_->calculateValueAtTime(holdTime);
  currentEvent_->setEndTime(holdTime);
  currentEvent_->setEndValue(holdValue);
}

void ParamRenderQueue::cancelAndHoldAtTime(double cancelTime) {
  // E2: handle the case with currentEvent_ first, since it is no longer in queue
  if (currentEvent_ && currentEvent_->isRampType() && cancelTime < currentEvent_->getEndTime()) {
    truncateCurrentEventAt(cancelTime);
    // Step 5: remove everything strictly after cancelTime
    eventQueue_.erase(eventQueue_.upperBound(cancelTime), eventQueue_.end());
    return;
  }

  // E2: find the first event with automationTime > cancelTime
  auto e2It = eventQueue_.upperBound(cancelTime);

  if (e2It != eventQueue_.end() && e2It->isRampType()) {
    // Spec step 3: E2 is a ramp — truncate it to end at cancelTime
    float holdValue = e2It->calculateValueAtTime(cancelTime);
    auto node = eventQueue_.extract(e2It);
    node.value().setEndTime(cancelTime);
    node.value().setEndValue(holdValue);
    auto insertPos = eventQueue_.upperBound(cancelTime);
    eventQueue_.insert(insertPos, std::move(node));
    // Step 5: remove everything strictly after cancelTime
    eventQueue_.erase(eventQueue_.upperBound(cancelTime), eventQueue_.end());
    return;
  }

  // Spec step 4: check E1 (last event with automationTime <= cancelTime)
  auto e1It = (e2It != eventQueue_.begin()) ? std::prev(e2It) : eventQueue_.end();

  if (e1It != eventQueue_.end()) {
    if (e1It->isSetTarget()) {
      // Insert setValueAtTime to freeze the exponential approach
      float holdValue = getValueOfPreviousEventAt(*e1It, cancelTime);
      eventQueue_.erase(e2It, eventQueue_.end());
      this->push(RenderParamEvent::setValue(holdValue, cancelTime));
      return;
    }

    if (e1It->getType() == ParamEventType::SET_VALUE_CURVE && cancelTime <= e1It->getEndTime()) {
      // Truncate curve; compute holdValue using original endTime to preserve sampling behaviour
      float holdValue = e1It->calculateValueAtTime(cancelTime);
      auto hint = std::next(e1It);
      auto node = eventQueue_.extract(e1It);
      node.value().setEndTime(cancelTime);
      node.value().setEndValue(holdValue);
      eventQueue_.insert(hint, std::move(node));
      // fall through to step 5
    }
    // All other E1 types (SET_VALUE, completed ramps): nothing to modify, fall through to step 5
  } else if (currentEvent_) {
    // No E1 in queue, but currentEvent_ exists — check if it needs to be truncated
    if (currentEvent_->isSetTarget()) {
      float holdValue = getValueOfPreviousEventAt(*currentEvent_, cancelTime);
      eventQueue_.erase(eventQueue_.begin(), eventQueue_.end());
      this->push(RenderParamEvent::setValue(holdValue, cancelTime));
      return;
    }

    if (currentEvent_->getType() == ParamEventType::SET_VALUE_CURVE &&
        cancelTime <= currentEvent_->getEndTime()) {
      truncateCurrentEventAt(cancelTime);
      // fall through to step 5
    }
  }

  // Step 5: remove all events strictly after cancelTime
  eventQueue_.erase(eventQueue_.upperBound(cancelTime), eventQueue_.end());
}

} // namespace audioapi
