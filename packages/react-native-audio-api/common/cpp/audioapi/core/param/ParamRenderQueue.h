#pragma once

#include <audioapi/core/param/ParamQueueBase.hpp>
#include <audioapi/core/param/RenderParamEvent.h>
#include <cstddef>
#include <optional>
#include <span>

namespace audioapi {

/// @brief A queue for managing audio parameter change events on the audio render thread.
/// @note The invariant of the queue is that its internal buffer always contains non-overlapping events.
///
/// @note Events store their times exactly as scheduled and interpolate on them.
/// Effect boundaries, however, live on the sample-frame grid
class ParamRenderQueue : public ParamQueueBase<RenderParamEvent> {
 public:
  explicit ParamRenderQueue(float initialValue, float sampleRate)
      : initialValue_(initialValue), sampleRate_(sampleRate) {}

  /// @brief Compute the value at a specific time based on the events in the queue.
  /// @param time The time at which to compute the value.
  /// @return The computed value at the given time, or std::nullopt if no events are active at that time.
  [[nodiscard]] std::optional<float> computeValueAtTime(double time);

  /// @brief Whether the value is constant over [@p startTime, @p endTime); a running SetTarget never is.
  /// @note Audio Thread only
  [[nodiscard]] bool isSettledBetween(double startTime, double endTime) const;

  /// @brief Writes one value per frame when a single ramp, setTargetAtTime or setValueCurveAtTime
  /// covers all of them, which avoids looking up the event for every frame.
  /// @param firstFrame Sample frame of the first value.
  /// @return False, with @p output untouched, when anything else applies: use @c computeValueAtTime.
  /// @note Audio Thread only
  [[nodiscard]] bool renderCurve(size_t firstFrame, std::span<float> output) const;

  /// @brief Push a new event into the queue, resolving its startValue and startTime based on neighboring events.
  /// @param event The new event to add to the queue.
  /// @return True if the event was successfully added, false if the queue is full.
  bool push(RenderParamEvent &&event) override;

  /// @brief Cancel scheduled parameter changes at or after the given time.
  /// Also cancels the already-promoted @c currentEvent_ when its automation time is at or after
  /// @p cancelTime (an in-flight ramp), restoring the value from before that automation as the spec requires.
  /// @param cancelTime The time at which to cancel scheduled changes.
  void cancelScheduledValues(double cancelTime) override;

  /// @brief Cancel scheduled parameter changes and hold the current value at the given time.
  /// @param cancelTime The time at which to cancel scheduled changes.
  void cancelAndHoldAtTime(double cancelTime);

 private:
  float initialValue_;
  float sampleRate_;

  /// @brief Snap a time to the exact time of its nearest sample frame
  [[nodiscard]] double snapToSampleFrameTime(double time) const;

  /// @brief Time from which @p event holds its end value; meaningless for SetTarget.
  /// @note Audio Thread only
  [[nodiscard]] double effectiveEndTime(const RenderParamEvent &event) const;

  /// @brief Truncate @c currentEvent_ at @p holdTime, freezing it at its value there.
  void truncateCurrentEventAt(double holdTime);

  /// @brief Resolve new event's startValue and startTime based on the previous event in the queue,
  /// and adjust neighboring events to maintain the invariant of non-overlapping events in the queue.
  /// @param event The new event to resolve around.
  void resolveEventValues(RenderParamEvent &event);

  /// @brief Compute the value of the previous event at a specific time.
  /// @param event The preceding event.
  /// @param time The time at which to get the value.
  /// @return The value of the event at the given time.
  static float getValueOfPreviousEventAt(const RenderParamEvent &event, double time);

  /// @brief The currently active event that has been popped from the queue but has not yet ended or been replaced.
  // This is needed to handle the case where there are no future events in the queue,
  // but we still need to compute values for the active event.
  std::optional<RenderParamEvent> currentEvent_ = std::nullopt;
};

} // namespace audioapi
