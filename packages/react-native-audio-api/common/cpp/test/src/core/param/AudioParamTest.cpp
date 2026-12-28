#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/effects/BiquadFilterNode.h>
#include <audioapi/core/effects/DelayNode.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/effects/PannerNode.h>
#include <audioapi/core/effects/StereoPannerNode.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/sources/AudioBufferSourceNode.h>
#include <audioapi/core/sources/ConstantSourceNode.h>
#include <audioapi/core/sources/OscillatorNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <test/src/AudioParamTestUtils.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace audioapi {

// NOLINTBEGIN

class AudioParamTest : public ::testing::Test {
 protected:
  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  static constexpr int sampleRate = 44100;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context = std::make_shared<OfflineAudioContext>(2, 5 * sampleRate, sampleRate, eventDispatcher);
  }
};

class TestableAudioParam : public AudioParam {
 public:
  explicit TestableAudioParam(
      float defaultValue,
      float minValue,
      float maxValue,
      std::shared_ptr<BaseAudioContext> context)
      : AudioParam(defaultValue, minValue, maxValue, context->getSampleRate()),
        sampleRate_(context->getSampleRate()) {}

  /// The k-rate value at exactly `time`, which need not fall on a sample frame.
  float process(double time) {
    return AudioParam::processKRateParam(
        RenderQuantum{
            .startFrame = static_cast<size_t>(std::llround(time * sampleRate_)),
            .startTime = time,
            .frames = RENDER_QUANTUM_SIZE});
  }

 private:
  float sampleRate_;
};

// --- Basic ---

TEST_F(AudioParamTest, ValueSetters) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  param.setValue(0.8);
  EXPECT_FLOAT_EQ(param.getValue(), 0.8);
  param.setValue(-0.5);
  EXPECT_FLOAT_EQ(param.getValue(), 0.0);
  param.setValue(1.5);
  EXPECT_FLOAT_EQ(param.getValue(), 1.0);
}

// No events scheduled — falls back to value_.
// process() memoizes per time; use a later time after setValue().
TEST_F(AudioParamTest, InitialValueIsClampedToTheNominalRange) {
  EXPECT_EQ(AudioParam(-1.0f, 0.0f, 1.0f, context->getSampleRate()).getValue(), 0.0f);
  EXPECT_EQ(AudioParam(2.0f, 0.0f, 1.0f, context->getSampleRate()).getValue(), 1.0f);
}

/// The value before the first event has to be the clamped one too, or modulation adds to the raw one.
TEST_F(AudioParamTest, SchedulingAnEventKeepsTheClampedInitialValue) {
  auto param = TestableAudioParam(2.0f, -1.0f, 1.0f, context);
  param.setValueAtTime(0.25f, 1.0);
  test::modulate(param, {-1.0f});
  EXPECT_EQ(param.process(0.0), 0.0f);
}

TEST_F(AudioParamTest, DefaultValueDoesNotFollowTheNodeOptions) {
  constexpr float OPTION = 0.25f;
  const float rate = context->getSampleRate();
  const auto expectValues = [&](const std::shared_ptr<AudioParam> &param, float defaultValue) {
    EXPECT_EQ(param->getDefaultValue(), defaultValue);
    EXPECT_EQ(param->getValue(), OPTION);
  };

  GainOptions gain;
  gain.gain = OPTION;
  expectValues(GainNode(rate, gain).getGainParam(), 1.0f);

  DelayOptions delay;
  delay.delayTime = OPTION;
  expectValues(DelayNode(rate, delay).getDelayTimeParam(), 0.0f);

  StereoPannerOptions stereoPanner;
  stereoPanner.pan = OPTION;
  expectValues(StereoPannerNode(rate, stereoPanner).getPanParam(), 0.0f);

  BiquadFilterOptions biquad;
  biquad.frequency = biquad.detune = biquad.Q = biquad.gain = OPTION;
  const BiquadFilterNode filter(rate, biquad);
  expectValues(filter.getFrequencyParam(), 350.0f);
  expectValues(filter.getDetuneParam(), 0.0f);
  expectValues(filter.getQParam(), 1.0f);
  expectValues(filter.getGainParam(), 0.0f);

  PannerOptions panner;
  panner.positionX = panner.positionY = panner.positionZ = OPTION;
  panner.orientationX = panner.orientationY = panner.orientationZ = OPTION;
  const PannerNode pannerNode(rate, nullptr, panner);
  expectValues(pannerNode.getPositionXParam(), 0.0f);
  expectValues(pannerNode.getPositionYParam(), 0.0f);
  expectValues(pannerNode.getPositionZParam(), 0.0f);
  expectValues(pannerNode.getOrientationXParam(), 1.0f);
  expectValues(pannerNode.getOrientationYParam(), 0.0f);
  expectValues(pannerNode.getOrientationZParam(), 0.0f);

  OscillatorOptions oscillator;
  oscillator.frequency = oscillator.detune = OPTION;
  const OscillatorNode oscillatorNode(context, oscillator);
  expectValues(oscillatorNode.getFrequencyParam(), 440.0f);
  expectValues(oscillatorNode.getDetuneParam(), 0.0f);

  ConstantSourceOptions constantSource;
  constantSource.offset = OPTION;
  expectValues(ConstantSourceNode(context, constantSource).getOffsetParam(), 1.0f);

  BaseAudioBufferSourceOptions bufferSource;
  bufferSource.playbackRate = bufferSource.detune = OPTION;
  const AudioBufferSourceNode bufferSourceNode(context, AudioBufferSourceOptions(bufferSource));
  expectValues(bufferSourceNode.getPlaybackRateParam(), 1.0f);
  expectValues(bufferSourceNode.getDetuneParam(), 0.0f);
}

TEST_F(AudioParamTest, NoEventsReturnsCurrentValue) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  EXPECT_FLOAT_EQ(param.process(0.0), 0.5f);
  EXPECT_FLOAT_EQ(param.process(1.0), 0.5f);

  param.setValue(0.7f);
  EXPECT_FLOAT_EQ(param.process(2.0), 0.7f);
}

// --- Event types ---

TEST_F(AudioParamTest, SetValueAtTime) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  param.setValueAtTime(0.8, 0.1);
  param.setValueAtTime(0.3, 0.2);

  EXPECT_FLOAT_EQ(param.process(0.05), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.1), 0.8f);
  EXPECT_FLOAT_EQ(param.process(0.15), 0.8f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.3f);
  EXPECT_FLOAT_EQ(param.process(0.25), 0.3f);
}

TEST_F(AudioParamTest, LinearRampToValueAtTime) {
  auto param = TestableAudioParam(0, 0, 1.0, context);
  param.linearRampToValueAtTime(1.0, 0.2);

  EXPECT_FLOAT_EQ(param.process(0.05), 0.25f);
  EXPECT_FLOAT_EQ(param.process(0.1), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.15), 0.75f);
  EXPECT_FLOAT_EQ(param.process(0.2), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.25), 1.0f);
}

TEST_F(AudioParamTest, ExponentialRampToValueAtTime) {
  auto param = TestableAudioParam(0.1, 0.0, 1.0, context);
  param.exponentialRampToValueAtTime(1.0, 0.2);
  // value(time) = startValue * (endValue/startValue)^((time - startTime)/(endTime - startTime))
  // value(time) = 0.1 * (1.0/0.1)^((time - 0.0)/(0.2 - 0.0))

  EXPECT_NEAR(param.process(0.05), 0.17783f, 1e-5f);
  EXPECT_NEAR(param.process(0.1), 0.316228f, 1e-5f);
  EXPECT_NEAR(param.process(0.15), 0.562341f, 1e-5f);
  EXPECT_FLOAT_EQ(param.process(0.2), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.25), 1.0f);
}

TEST_F(AudioParamTest, SetTargetAtTime) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setTargetAtTime(1.0, 0.1, 0.1);
  // value(time) = target + (startValue - target) * exp(-(time - startTime)/timeConstant)
  // value(time) = 1.0 + (0.0 - 1.0) * exp(-time/0.1)

  EXPECT_FLOAT_EQ(param.process(0.05), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.1), 0.0f);
  EXPECT_NEAR(param.process(0.15), 0.393469f, 1e-5f);
  EXPECT_NEAR(param.process(0.2), 0.632120f, 1e-5f);
  EXPECT_NEAR(param.process(0.25), 0.776869f, 1e-5f);
  EXPECT_NEAR(param.process(0.5), 0.981684f, 1e-5f);
}

TEST_F(AudioParamTest, SetValueCurveAtTime) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValue(0.5);
  auto curve = std::make_shared<AudioArray>(5);
  auto curveSpan = curve->span();
  curveSpan[0] = 0.1f;
  curveSpan[1] = 0.4f;
  curveSpan[2] = 0.2f;
  curveSpan[3] = 0.8f;
  curveSpan[4] = 0.5f;
  param.setValueCurveAtTime(curve, 0.1, 0.2);
  // 5 elements over 0.2s => each element is 0.04s apart

  EXPECT_FLOAT_EQ(param.process(0.05), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.1), 0.1f);
  // k = 4/0.2 * (0.14 - 0.1) = 0.8 -> floor is 0
  // linear interpolation between 0 and 1 -> 0.1 + (0.4 - 0.1) * 0.8 = 0.34
  EXPECT_FLOAT_EQ(param.process(0.14), 0.34f);
  // k = 4/0.2 * (0.18 - 0.1) = 1.6 -> floor is 1
  // linear interpolation between 1 and 2 -> 0.4 + (0.2 - 0.4) * 0.6 = 0.28
  EXPECT_FLOAT_EQ(param.process(0.18), 0.28f);
  // k = 4/0.2 * (0.22 - 0.1) = 2.4 -> floor is 2
  // linear interpolation between 2 and 3 -> 0.2 + (0.8 - 0.2) * 0.4 = 0.44
  EXPECT_FLOAT_EQ(param.process(0.22), 0.44f);
  // k = 4/0.2 * (0.26 - 0.1) = 3.2 -> floor is 3
  // linear interpolation between 3 and 4 -> 0.8 + (0.5 - 0.8) * 0.2 = 0.74
  EXPECT_FLOAT_EQ(param.process(0.26), 0.74f);
  // k = 4/0.2 * (0.3 - 0.1) = 4.0 -> floor is 4
  // at or after end of curve -> last value
  EXPECT_FLOAT_EQ(param.process(0.35), 0.5f);
}

// --- Insertion between elements ---

// Insert a linear ramp between two setValueAtTime events.
TEST_F(AudioParamTest, LinearRampInsertedBetweenSetValueAtTimeEvents) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.2, 0.1);
  param.setValueAtTime(0.8, 0.3);
  // Insert ramp between them — ramps from 0.2 to 0.6 over [0.1, 0.2]
  param.linearRampToValueAtTime(0.6, 0.2);

  EXPECT_FLOAT_EQ(param.process(0.05), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.1), 0.2f);
  // midpoint: 0.2 + (0.6 - 0.2) * 0.5
  EXPECT_FLOAT_EQ(param.process(0.15), 0.4f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.6f);
  EXPECT_FLOAT_EQ(param.process(0.25), 0.6f);
  EXPECT_FLOAT_EQ(param.process(0.3), 0.8f);
}

// Insert an exponential ramp between two setValueAtTime events.
TEST_F(AudioParamTest, ExponentialRampInsertedBetweenSetValueAtTimeEvents) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.1, 0.0);
  param.setValueAtTime(0.8, 0.4);
  // Insert exponential ramp: value(t) = 0.1 * 10^(t/0.2)
  param.exponentialRampToValueAtTime(1.0, 0.2);

  EXPECT_FLOAT_EQ(param.process(0.0), 0.1f);
  EXPECT_NEAR(param.process(0.1), 0.1f * std::pow(10.0f, 0.5f), 1e-5f);
  EXPECT_FLOAT_EQ(param.process(0.2), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.3), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.4), 0.8f);
}

// Insert a setValueAtTime before an already-scheduled ramp;
// the ramp's startTime and startValue update to chain from the new event.
TEST_F(AudioParamTest, SetValueAtTimeInsertedBeforeRampUpdatesRampChain) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.linearRampToValueAtTime(1.0, 0.4);
  // ramp should now start from 0.5 at t=0.2
  param.setValueAtTime(0.5, 0.2);

  EXPECT_FLOAT_EQ(param.process(0.1), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.5f);
  // midpoint: 0.5 + (1.0 - 0.5) * 0.5
  EXPECT_FLOAT_EQ(param.process(0.3), 0.75f);
  EXPECT_FLOAT_EQ(param.process(0.4), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.5), 1.0f);
}

// Insert a setValueAtTime between two ramps: second ramp's startTime/startValue update.
TEST_F(AudioParamTest, SetValueAtTimeInsertedBetweenTwoRamps) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.linearRampToValueAtTime(0.5, 0.2); // ramp1: 0->0.5 over [0, 0.2]
  param.linearRampToValueAtTime(1.0, 0.4); // ramp2: 0.5->1.0 over [0.2, 0.4]
  // Insert setValue at t=0.2 — ramp2 now starts at 0.3
  param.setValueAtTime(0.3, 0.2);

  // midpoint of ramp1: 0 + 0.5 * 0.5
  EXPECT_FLOAT_EQ(param.process(0.1), 0.25f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.3f);
  // midpoint of ramp2: 0.3 + (1.0 - 0.3) * 0.5
  EXPECT_NEAR(param.process(0.3), 0.65f, 1e-5f);
  EXPECT_FLOAT_EQ(param.process(0.4), 1.0f);
}

// Insert a setValueAtTime after a setTarget: resolveEventValues caps setTarget's endTime.
TEST_F(AudioParamTest, SetValueAtTimeInsertedAfterSetTargetCapsIt) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  // value(t) = 1.0 - exp(-t/0.1)
  param.setTargetAtTime(1.0, 0.0, 0.1);
  param.setValueAtTime(0.5, 0.2);

  EXPECT_NEAR(param.process(0.1), 1.0f - std::exp(-1.0f), 1e-5f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.3), 0.5f);
}

// --- cancelScheduledValues ---

TEST_F(AudioParamTest, CancelScheduledValues) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.8, 0.1);
  param.setValueAtTime(0.3, 0.2);
  param.linearRampToValueAtTime(1.0, 0.4);
  param.cancelScheduledValues(0.15);

  EXPECT_FLOAT_EQ(param.process(0.05), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.1), 0.8f);
  EXPECT_FLOAT_EQ(param.process(0.15), 0.8f);
  // Events after cancel time are removed -> stays at last value
  EXPECT_FLOAT_EQ(param.process(0.2), 0.8f);
  EXPECT_FLOAT_EQ(param.process(0.25), 0.8f);
}

// Cancel before all events empties the queue; falls back to value_.
TEST_F(AudioParamTest, CancelScheduledValuesBeforeAllEvents) {
  auto param = TestableAudioParam(0.3, 0.0, 1.0, context);
  param.setValueAtTime(0.5, 0.1);
  param.setValueAtTime(0.8, 0.2);
  param.cancelScheduledValues(0.05);

  EXPECT_FLOAT_EQ(param.process(0.05), 0.3f);
  EXPECT_FLOAT_EQ(param.process(0.1), 0.3f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.3f);
}

// Cancel after all events is a no-op.
TEST_F(AudioParamTest, CancelScheduledValuesAfterAllEventsIsNoop) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.5, 0.1);
  param.cancelScheduledValues(0.5);

  EXPECT_FLOAT_EQ(param.process(0.1), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.3), 0.5f);
}

// Cancel at exactly an event's automationTime removes that event.
TEST_F(AudioParamTest, CancelScheduledValuesAtExactEventTime) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.5, 0.1);
  param.setValueAtTime(0.8, 0.2);
  param.cancelScheduledValues(0.2); // event at 0.1 survives, event at 0.2 removed

  EXPECT_FLOAT_EQ(param.process(0.1), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.3), 0.5f);
}

// Cancel at the curve's startTime (= automationTime) removes the curve.
TEST_F(AudioParamTest, CancelScheduledValuesAtCurveStart) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  auto curve = std::make_shared<AudioArray>(2);
  curve->span()[0] = 0.0f;
  curve->span()[1] = 1.0f;
  param.setValueCurveAtTime(curve, 0.2, 0.2); // automationTime = startTime = 0.2
  param.cancelScheduledValues(0.2);

  EXPECT_FLOAT_EQ(param.process(0.2), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.4), 0.0f);
}

// Cancel mid-way through a curve's time range leaves the curve intact because
// automationTime (= startTime) is strictly before cancelTime.
TEST_F(AudioParamTest, CancelScheduledValuesWithinCurveRangeLeavesCurveIntact) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  auto curve = std::make_shared<AudioArray>(2);
  curve->span()[0] = 0.0f;
  curve->span()[1] = 1.0f;
  param.setValueCurveAtTime(curve, 0.0, 0.4); // automationTime = 0.0
  param.setValueAtTime(0.5, 0.6);
  param.cancelScheduledValues(0.2); // curve survives; event at 0.6 removed

  EXPECT_FLOAT_EQ(param.process(0.0), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.4), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.6), 1.0f); // event gone — holds
}

// Cancel at a setTarget's startTime removes it.
TEST_F(AudioParamTest, CancelScheduledValuesAtSetTargetStart) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.5, 0.1);
  param.setTargetAtTime(1.0, 0.2, 0.1); // automationTime = startTime = 0.2
  param.cancelScheduledValues(0.2);     // removes setTarget; setValueAtTime survives

  EXPECT_FLOAT_EQ(param.process(0.1), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.5), 0.5f);
}

// Cancel after a setTarget's startTime does NOT remove it.
TEST_F(AudioParamTest, CancelScheduledValuesAfterSetTargetStartLeavesIt) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setTargetAtTime(1.0, 0.0, 0.1);
  param.setValueAtTime(0.5, 0.3);
  param.cancelScheduledValues(0.2); // setTarget survives; event at 0.3 removed

  EXPECT_NEAR(param.process(0.1), 1.0f - std::exp(-1.0f), 1e-5f);
  // setTarget continues indefinitely
  EXPECT_NEAR(param.process(0.3), 1.0f - std::exp(-3.0f), 1e-5f);
}

// --- cancelScheduledValues against an in-flight event (issue #1266) ---
// Once the render thread has promoted a ramp into currentEvent_, cancelling it must still
// remove it: the spec restores the value from before the automation.

TEST_F(AudioParamTest, CancelScheduledValuesDuringInFlightLinearRampRestoresPreviousValue) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(1.0, 0.0);
  param.linearRampToValueAtTime(0.0, 10.0);

  EXPECT_FLOAT_EQ(param.process(5.0), 0.5f); // ramp is now currentEvent_

  param.cancelScheduledValues(5.0);

  EXPECT_FLOAT_EQ(param.process(5.5), 1.0f);
  EXPECT_FLOAT_EQ(param.process(7.5), 1.0f);
  EXPECT_FLOAT_EQ(param.process(12.0), 1.0f);
}

TEST_F(AudioParamTest, CancelScheduledValuesDuringInFlightExponentialRampRestoresPreviousValue) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(1.0, 0.0);
  param.exponentialRampToValueAtTime(0.01, 1.0);

  EXPECT_NEAR(param.process(0.5), 0.1f, 1e-5f); // ramp is now currentEvent_

  param.cancelScheduledValues(0.5);

  EXPECT_FLOAT_EQ(param.process(0.6), 1.0f);
  EXPECT_FLOAT_EQ(param.process(2.0), 1.0f);
}

TEST_F(AudioParamTest, CancelScheduledValuesBeforeInFlightRampEndLeavesQueueClean) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(1.0, 0.0);
  param.linearRampToValueAtTime(0.0, 10.0);
  param.setValueAtTime(0.3, 12.0);

  EXPECT_FLOAT_EQ(param.process(5.0), 0.5f);

  param.cancelScheduledValues(5.0); // removes the ramp and the event at 12.0

  EXPECT_FLOAT_EQ(param.process(6.0), 1.0f);
  EXPECT_FLOAT_EQ(param.process(12.0), 1.0f);
  EXPECT_FLOAT_EQ(param.process(13.0), 1.0f);
}

TEST_F(AudioParamTest, SetValueAtTimeAfterCancellingInFlightRampAppliesImmediately) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(1.0, 0.0);
  param.linearRampToValueAtTime(0.0, 10.0);

  EXPECT_FLOAT_EQ(param.process(5.0), 0.5f);

  param.cancelScheduledValues(5.0);
  param.setValueAtTime(0.2, 5.0);

  EXPECT_FLOAT_EQ(param.process(5.1), 0.2f);
  EXPECT_FLOAT_EQ(param.process(9.9), 0.2f);
  EXPECT_FLOAT_EQ(param.process(10.5), 0.2f);
}

// The retargeting idiom from the issue report: cancel + setValueAtTime + setTargetAtTime mid-ramp.
// The value must follow setTargetAtTime from the cancel point on, with no jump when the cancelled
// ramp would originally have ended.
TEST_F(AudioParamTest, SetTargetAfterCancellingInFlightRampHasNoDiscontinuity) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(1.0, 0.0);
  param.linearRampToValueAtTime(0.0, 10.0);

  EXPECT_FLOAT_EQ(param.process(5.0), 0.5f);

  param.cancelScheduledValues(5.0);
  param.setValueAtTime(0.0, 5.0);
  param.setTargetAtTime(0.8, 5.0, 1.0);

  auto expected = [](double t) {
    return 0.8f * (1.0f - std::exp(-static_cast<float>(t - 5.0)));
  };

  EXPECT_NEAR(param.process(5.5), expected(5.5), 1e-5f);
  EXPECT_NEAR(param.process(9.9), expected(9.9), 1e-5f);
  EXPECT_NEAR(param.process(10.1), expected(10.1), 1e-5f);
  EXPECT_NEAR(param.process(12.0), expected(12.0), 1e-5f);
}

TEST_F(AudioParamTest, LinearRampAfterCancellingInFlightRampStartsFromRestoredValue) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(1.0, 0.0);
  param.linearRampToValueAtTime(0.0, 10.0);

  EXPECT_FLOAT_EQ(param.process(5.0), 0.5f);

  param.cancelScheduledValues(5.0);
  param.setValueAtTime(1.0, 5.0);
  param.linearRampToValueAtTime(0.0, 7.0);

  EXPECT_FLOAT_EQ(param.process(6.0), 0.5f);
  EXPECT_FLOAT_EQ(param.process(7.0), 0.0f);
  EXPECT_FLOAT_EQ(param.process(10.5), 0.0f);
}

// A setTarget already promoted into currentEvent_ has automationTime < cancelTime: it survives,
// matching the queue-side rule pinned by CancelScheduledValuesAfterSetTargetStartLeavesIt.
TEST_F(AudioParamTest, CancelScheduledValuesAfterInFlightSetTargetStartLeavesIt) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setTargetAtTime(1.0, 0.0, 0.1);
  param.setValueAtTime(0.5, 0.3);

  EXPECT_NEAR(param.process(0.1), 1.0f - std::exp(-1.0f), 1e-5f);

  param.cancelScheduledValues(0.2);

  EXPECT_NEAR(param.process(0.3), 1.0f - std::exp(-3.0f), 1e-5f);
}

// --- cancelAndHoldAtTime against an in-flight ramp ---

TEST_F(AudioParamTest, CancelAndHoldAtTimeDuringInFlightLinearRampHoldsRampValue) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.0, 0.0);
  param.linearRampToValueAtTime(1.0, 1.0);
  param.setValueAtTime(0.2, 2.0);

  EXPECT_FLOAT_EQ(param.process(0.25), 0.25f); // ramp is now currentEvent_

  param.cancelAndHoldAtTime(0.5);

  EXPECT_FLOAT_EQ(param.process(0.4), 0.4f);
  EXPECT_FLOAT_EQ(param.process(0.5), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.9), 0.5f);
  EXPECT_FLOAT_EQ(param.process(2.5), 0.5f);
}

// --- cancelAndHoldAtTime ---

// No events: no-op, value_ is returned.
TEST_F(AudioParamTest, CancelAndHoldAtTimeWithNoEvents) {
  auto param = TestableAudioParam(0.4, 0.0, 1.0, context);
  param.cancelAndHoldAtTime(0.5);

  EXPECT_FLOAT_EQ(param.process(0.5), 0.4f);
  EXPECT_FLOAT_EQ(param.process(1.0), 0.4f);
}

// E2 is a linear ramp: truncate it to end at cancelTime.
TEST_F(AudioParamTest, CancelAndHoldAtTime) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.8, 0.1);
  param.linearRampToValueAtTime(1.0, 0.2);
  // holdValue at t=0.15: 0.8 + (1.0 - 0.8) * 0.5 = 0.9
  param.cancelAndHoldAtTime(0.15);

  EXPECT_FLOAT_EQ(param.process(0.05), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.1), 0.8f);
  EXPECT_FLOAT_EQ(param.process(0.15), 0.9f);
  // Events after cancel time are removed -> stays at last value
  EXPECT_FLOAT_EQ(param.process(0.2), 0.9f);
  EXPECT_FLOAT_EQ(param.process(0.25), 0.9f);
}

// E2 is an exponential ramp: truncation exactly preserves values before cancelTime.
TEST_F(AudioParamTest, CancelAndHoldAtTimeWithExponentialRamp) {
  auto param = TestableAudioParam(0.1, 0.0, 1.0, context);
  // value(t) = 0.1 * 10^(t/0.2), holdValue = 0.1 * 10^0.5
  param.exponentialRampToValueAtTime(1.0, 0.2);
  param.cancelAndHoldAtTime(0.1);

  const float holdValue = 0.1f * std::pow(10.0f, 0.5f);

  EXPECT_NEAR(param.process(0.05), 0.1f * std::pow(10.0f, 0.25f), 1e-5f);
  EXPECT_NEAR(param.process(0.1), holdValue, 1e-5f);
  EXPECT_NEAR(param.process(0.3), holdValue, 1e-5f);
}

// E1 is setTarget (in queue): insert a setValueAtTime at cancelTime to freeze it.
TEST_F(AudioParamTest, CancelAndHoldAtTimeWithSetTarget) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  // value(t) = 1.0 - exp(-t/0.1), holdValue = 1.0 - exp(-1)
  param.setTargetAtTime(1.0, 0.0, 0.1);
  param.cancelAndHoldAtTime(0.1);

  const float holdValue = 1.0f - std::exp(-1.0f);

  EXPECT_NEAR(param.process(0.05), 1.0f - std::exp(-0.5f), 1e-5f);
  EXPECT_NEAR(param.process(0.1), holdValue, 1e-5f);
  EXPECT_NEAR(param.process(0.2), holdValue, 1e-5f);
  EXPECT_NEAR(param.process(1.0), holdValue, 1e-5f);
}

// E1 is setTarget already in currentEvent_ (drained from queue): still freezes correctly.
TEST_F(AudioParamTest, CancelAndHoldAtTimeWithCurrentEventSetTarget) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setTargetAtTime(1.0, 0.0, 0.1);

  // Advance time to drain setTarget into currentEvent_
  EXPECT_NEAR(param.process(0.1), 1.0f - std::exp(-1.0f), 1e-5f);

  // holdValue at t=0.2: 1.0 - exp(-2)
  param.cancelAndHoldAtTime(0.2);

  const float holdValue = 1.0f - std::exp(-2.0f);

  EXPECT_NEAR(param.process(0.2), holdValue, 1e-5f);
  EXPECT_NEAR(param.process(0.5), holdValue, 1e-5f);
}

// E1 is setValueCurve within range: truncate curve at cancelTime.
// holdValue is computed using the original duration for sampling accuracy.
TEST_F(AudioParamTest, CancelAndHoldAtTimeWithSetValueCurveWithinRange) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  // 5-element linear curve [0, 0.25, 0.5, 0.75, 1.0] over [0.0, 0.4]
  auto curve = std::make_shared<AudioArray>(5);
  for (int i = 0; i < 5; ++i) {
    curve->span()[i] = i * 0.25f;
  }
  param.setValueCurveAtTime(curve, 0.0, 0.4);
  // cancelTime = 0.2: k = floor(4/0.4 * 0.2) = 2 -> holdValue = curve[2] = 0.5
  param.cancelAndHoldAtTime(0.2);

  EXPECT_FLOAT_EQ(param.process(0.2), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.3), 0.5f);
  EXPECT_FLOAT_EQ(param.process(1.0), 0.5f);
}

// E1 is setValueCurve past its end: only removes later events, curve unmodified.
TEST_F(AudioParamTest, CancelAndHoldAtTimeWithSetValueCurveAfterRange) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  auto curve = std::make_shared<AudioArray>(2);
  curve->span()[0] = 0.0f;
  curve->span()[1] = 1.0f;
  param.setValueCurveAtTime(curve, 0.0, 0.2); // curve ends at t=0.2
  param.setValueAtTime(0.5, 0.4);
  param.cancelAndHoldAtTime(0.3); // after curve end — event at 0.4 removed

  EXPECT_FLOAT_EQ(param.process(0.2), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.3), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.4), 1.0f); // event gone — holds
}

// --- Clamping (process output) ---

// processKRateParam clamps the automated value to [minValue, maxValue].
TEST_F(AudioParamTest, ProcessKRateClampsAutomatedValue) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(2.0, 0.0);
  EXPECT_FLOAT_EQ(param.process(0.0), 1.0f);

  param.setValueAtTime(-2.0, 1.0);
  EXPECT_FLOAT_EQ(param.process(1.0), 0.0f);
}

TEST_F(AudioParamTest, ProcessKRateClampsModulatedSum) {
  auto param = TestableAudioParam(0.8, 0.0, 1.0, context);
  test::modulate(param, {0.5f});
  EXPECT_FLOAT_EQ(param.process(0.0), 1.0f);
}

TEST_F(AudioParamTest, ProcessARateClampsEverySample) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(2.0, 0.0);
  auto out = param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 8))
                 ->getChannel(0)
                 ->span();
  for (int i = 0; i < 8; ++i) {
    EXPECT_FLOAT_EQ(out[i], 1.0f);
  }
}

// Web Audio §1.6.3 clips only the computed output; interpolation uses
// unclipped intrinsic values.
TEST_F(AudioParamTest, SpecOvershootingLinearRampClampsOutput) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.0, 0.0);
  param.linearRampToValueAtTime(4.0, 1.0);
  param.linearRampToValueAtTime(0.0, 2.0);

  EXPECT_FLOAT_EQ(param.process(0.0), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.8f);
  EXPECT_FLOAT_EQ(param.process(0.25), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.5), 1.0f);
  EXPECT_FLOAT_EQ(param.process(1.0), 1.0f);

  EXPECT_FLOAT_EQ(param.process(1.5), 1.0f);
  EXPECT_FLOAT_EQ(param.process(1.75), 1.0f);
  EXPECT_FLOAT_EQ(param.process(1.9), 0.4f);
  EXPECT_FLOAT_EQ(param.process(2.0), 0.0f);
}

// A-rate quantum that straddles the clamp boundary: early samples follow the
// unclamped ramp; later samples saturate at maxValue.
TEST_F(AudioParamTest, SpecOvershootingLinearRampARateStraddlesClamp) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.0, 0.0);
  param.linearRampToValueAtTime(4.0, 1.0);

  // The intrinsic ramp reaches the nominal maximum at 0.25 seconds.
  constexpr double startTime = 0.249;
  constexpr int frames = 128;
  auto out = param.processARateParam(test::quantumAt(startTime, context->getSampleRate(), frames))
                 ->getChannel(0)
                 ->span();
  const double timeStep = 1.0 / sampleRate;

  for (int i = 0; i < frames; ++i) {
    const double t = startTime + static_cast<double>(i) * timeStep;
    const float intrinsic = static_cast<float>(4.0 * t);
    const float expected = std::min(intrinsic, 1.0f);
    EXPECT_NEAR(out[i], expected, 1e-5f) << "i=" << i << " t=" << t;
  }
}

TEST_F(AudioParamTest, LinearRampEndAboveMaxClampsOutput) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.5, 0.0);
  param.linearRampToValueAtTime(2.0, 1.0);

  EXPECT_FLOAT_EQ(param.process(0.0), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.2), 0.8f);
  EXPECT_FLOAT_EQ(param.process(0.5), 1.0f);
  EXPECT_FLOAT_EQ(param.process(1.0), 1.0f);
}

// exponentialRamp with end above max: output never exceeds maxValue.
TEST_F(AudioParamTest, ExponentialRampEndAboveMaxClampsOutput) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  param.setValueAtTime(0.5, 0.0);
  param.exponentialRampToValueAtTime(4.0, 1.0);

  EXPECT_FLOAT_EQ(param.process(0.0), 0.5f);
  EXPECT_FLOAT_EQ(param.process(0.5), 1.0f);
  EXPECT_FLOAT_EQ(param.process(1.0), 1.0f);
}

TEST_F(AudioParamTest, SetTargetAboveMaxClampsOutput) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.0, 0.0);
  param.setTargetAtTime(2.0, 0.0, 0.01);

  EXPECT_FLOAT_EQ(param.process(0.0), 0.0f);
  EXPECT_FLOAT_EQ(param.process(0.1), 1.0f);
  EXPECT_FLOAT_EQ(param.process(1.0), 1.0f);
}

TEST_F(AudioParamTest, SetValueCurveOutsideRangeClampsOutput) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  auto curve = std::make_shared<AudioArray>(4);
  curve->span()[0] = -1.0f;
  curve->span()[1] = 0.5f;
  curve->span()[2] = 2.0f;
  curve->span()[3] = 0.25f;
  param.setValueCurveAtTime(curve, 0.0, 1.0);

  EXPECT_FLOAT_EQ(param.process(0.0), 0.0f);
  EXPECT_FLOAT_EQ(param.process(1.0 / 3.0), 0.5f);
  EXPECT_FLOAT_EQ(param.process(2.0 / 3.0), 1.0f);
  EXPECT_FLOAT_EQ(param.process(1.0), 0.25f);
}

// cancelAndHold during an overshooting ramp: hold samples unclamped intrinsic (2),
// but process output still clamps to the nominal range.
TEST_F(AudioParamTest, CancelAndHoldDuringOvershootClampsOutput) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setValueAtTime(0.0, 0.0);
  param.linearRampToValueAtTime(4.0, 1.0);
  // The hold captures the unclipped intrinsic value of 2.0.
  param.cancelAndHoldAtTime(0.5);

  EXPECT_FLOAT_EQ(param.process(0.5), 1.0f);
  EXPECT_FLOAT_EQ(param.process(0.8), 1.0f);
  EXPECT_FLOAT_EQ(param.process(2.0), 1.0f);
}

// --- Idempotency (argument-keyed memoization) ---

// Repeated processKRateParam for the same time returns the cache; modulation is consumed once.
TEST_F(AudioParamTest, ProcessKRateIsIdempotent) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  test::modulate(param, {0.3f});

  EXPECT_FLOAT_EQ(param.process(0.0), 0.8f);
  EXPECT_FLOAT_EQ(param.process(0.0), 0.8f);
  EXPECT_FLOAT_EQ(param.process(1.0), 0.5f) << "modulation must not outlive its quantum";
}

TEST_F(AudioParamTest, ProcessKRateRecomputesForNewTime) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  param.setValueAtTime(0.2, 0.0);
  param.setValueAtTime(0.9, 1.0);

  EXPECT_FLOAT_EQ(param.process(0.0), 0.2f);
  EXPECT_FLOAT_EQ(param.process(1.0), 0.9f);
}

// Repeated processARateParam for the same (framesToProcess, time) returns the cache;
// modulation is consumed once.
TEST_F(AudioParamTest, ProcessARateIsIdempotent) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  test::modulate(param, std::vector(4, 0.1f));

  auto out1 = param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 4))
                  ->getChannel(0)
                  ->span();
  EXPECT_FLOAT_EQ(out1[0], 0.6f); // 0.5 + 0.1

  auto out2 = param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 4))
                  ->getChannel(0)
                  ->span();
  EXPECT_FLOAT_EQ(out2[0], 0.6f); // cache hit, not 0.5

  auto next = param.processARateParam(test::quantumAt(1.0, context->getSampleRate(), 4))
                  ->getChannel(0)
                  ->span();
  EXPECT_FLOAT_EQ(next[0], 0.5f) << "modulation must not outlive its quantum";
}

TEST_F(AudioParamTest, NaNModulationIsReplacedByDefaultValue) {
  constexpr float nan = std::numeric_limits<float>::quiet_NaN();
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  auto modulate = [&param](float first, float second) {
    test::modulate(param, {first, second});
  };

  // Settled value: the single-add shortcut.
  param.setValue(0.2f);
  modulate(nan, 0.1f);
  auto settled = param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 2))
                     ->getChannel(0)
                     ->span();
  EXPECT_FLOAT_EQ(settled[0], 0.5f);
  EXPECT_FLOAT_EQ(settled[1], 0.3f);

  // Automation in flight: the per-frame path.
  param.linearRampToValueAtTime(0.2f, 1.0);
  modulate(nan, 0.1f);
  auto automated = param.processARateParam(test::quantumAt(0.5, context->getSampleRate(), 2))
                       ->getChannel(0)
                       ->span();
  EXPECT_FLOAT_EQ(automated[0], 0.5f);
  EXPECT_FALSE(std::isnan(automated[1]));

  modulate(nan, 0.0f);
  EXPECT_FLOAT_EQ(param.process(2.0), 0.5f);
}

// --- Settled shortcut ---

TEST_F(AudioParamTest, SettledValueWaitsForRampToEnd) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.linearRampToValueAtTime(1.0, 0.1);

  EXPECT_FALSE(
      param.settledValueAt(test::quantumAt(0.0, context->getSampleRate(), 128)).has_value());
  param.processARateParam(
      test::quantumAt(
          0.2, context->getSampleRate(), 128)); // promotes the finished ramp out of the queue
  ASSERT_TRUE(
      param.settledValueAt(test::quantumAt(0.3, context->getSampleRate(), 128)).has_value());
  EXPECT_FLOAT_EQ(*param.settledValueAt(test::quantumAt(0.3, context->getSampleRate(), 128)), 1.0f);
}

TEST_F(AudioParamTest, SetTargetNeverSettles) {
  auto param = TestableAudioParam(0.0, 0.0, 1.0, context);
  param.setTargetAtTime(1.0, 0.0, 0.01);
  param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 128));

  EXPECT_FALSE(
      param.settledValueAt(test::quantumAt(10.0, context->getSampleRate(), 128)).has_value());
}

TEST_F(AudioParamTest, SettledValueIsClamped) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  param.setValueAtTime(2.0, 0.0);
  param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 128));

  ASSERT_TRUE(
      param.settledValueAt(test::quantumAt(0.1, context->getSampleRate(), 128)).has_value());
  EXPECT_FLOAT_EQ(*param.settledValueAt(test::quantumAt(0.1, context->getSampleRate(), 128)), 1.0f);
}

TEST_F(AudioParamTest, ModulationBlocksSettledValueForOneQuantum) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  test::modulate(param, {});
  EXPECT_FALSE(
      param.settledValueAt(test::quantumAt(0.0, context->getSampleRate(), 128)).has_value());

  param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 128));
  EXPECT_TRUE(
      param.settledValueAt(test::quantumAt(0.1, context->getSampleRate(), 128)).has_value());
}

TEST_F(AudioParamTest, SettledARateStillAddsModulation) {
  auto param = TestableAudioParam(0.0, -10.0, 10.0, context);
  param.linearRampToValueAtTime(1.0, 0.01);
  param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 128));
  param.processARateParam(test::quantumAt(0.02, context->getSampleRate(), 128));

  std::vector<float> modulation(128);
  for (int i = 0; i < 128; ++i) {
    modulation[i] = 0.001f * static_cast<float>(i);
  }
  test::modulate(param, modulation);

  auto out = param.processARateParam(test::quantumAt(0.1, context->getSampleRate(), 128))
                 ->getChannel(0)
                 ->span();
  for (int i = 0; i < 128; ++i) {
    EXPECT_EQ(out[i], modulation[i] + 1.0f);
  }
}

TEST_F(AudioParamTest, SettledValueDefersToARateProcessedThisQuantum) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  test::modulate(param, {});
  param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 128));

  EXPECT_FALSE(
      param.settledValueAt(test::quantumAt(0.0, context->getSampleRate(), 128)).has_value());
  EXPECT_TRUE(
      param.settledValueAt(test::quantumAt(0.1, context->getSampleRate(), 128)).has_value());
}

TEST_F(AudioParamTest, PendingEventKeepsSettledUntilItsQuantum) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  param.setValueAtTime(0.5, 0.0);
  param.processARateParam(test::quantumAt(0.0, context->getSampleRate(), 128));
  param.setValueAtTime(0.8, 1.0);

  ASSERT_TRUE(
      param.settledValueAt(test::quantumAt(0.5, context->getSampleRate(), 128)).has_value());
  EXPECT_FLOAT_EQ(*param.settledValueAt(test::quantumAt(0.5, context->getSampleRate(), 128)), 0.5f);

  double straddlingQuantum = static_cast<double>(sampleRate - 64) / sampleRate;
  EXPECT_FALSE(
      param.settledValueAt(test::quantumAt(straddlingQuantum, context->getSampleRate(), 128))
          .has_value());
  auto out =
      param.processARateParam(test::quantumAt(straddlingQuantum, context->getSampleRate(), 128))
          ->getChannel(0)
          ->span();
  EXPECT_EQ(out[63], 0.5f);
  EXPECT_EQ(out[64], 0.8f);
}

TEST_F(AudioParamTest, FutureCurrentEventSettlesOnItsStartValue) {
  auto param = TestableAudioParam(0.5, 0.0, 1.0, context);
  param.setValueAtTime(0.8, 1.0);
  param.processARateParam(
      test::quantumAt(0.0, context->getSampleRate(), 128)); // promotes the not-yet-started event

  ASSERT_TRUE(
      param.settledValueAt(test::quantumAt(0.5, context->getSampleRate(), 128)).has_value());
  EXPECT_FLOAT_EQ(*param.settledValueAt(test::quantumAt(0.5, context->getSampleRate(), 128)), 0.5f);
  ASSERT_TRUE(
      param.settledValueAt(test::quantumAt(1.5, context->getSampleRate(), 128)).has_value());
  EXPECT_FLOAT_EQ(*param.settledValueAt(test::quantumAt(1.5, context->getSampleRate(), 128)), 0.8f);
}

/// Param: whether the ramps are exponential.
class AudioParamRampTest : public AudioParamTest, public ::testing::WithParamInterface<bool> {};

// The ramps start, meet and end inside quanta, so this crosses between the whole-quantum and the
// per-frame rendering.
TEST_P(AudioParamRampTest, ARateFollowsTheFormulaOnEveryFrame) {
  const bool exponential = GetParam();
  const float rate = context->getSampleRate();
  const double start = 100.3 / rate;
  const double middle = 1000.7 / rate;
  const double end = 2500.2 / rate;
  auto param = TestableAudioParam(10.0f, -10000.0f, 10000.0f, context);
  param.setValueAtTime(20.0f, start);
  if (exponential) {
    param.exponentialRampToValueAtTime(5000.0f, middle);
    param.exponentialRampToValueAtTime(0.5f, end);
  } else {
    param.linearRampToValueAtTime(5000.0f, middle);
    param.linearRampToValueAtTime(-300.0f, end);
  }

  auto ramp = [&](double from, double to, double t0, double t1, double time) {
    const double position = (time - t0) / (t1 - t0);
    return exponential ? from * std::pow(to / from, position) : from + (to - from) * position;
  };
  for (int q = 0; q < 25; ++q) {
    const auto quantum = test::quantumAt(static_cast<double>(q) * 128 / rate, rate, 128);
    const float offset = q % 2 == 0 ? 0.0f : 3.0f;
    if (offset != 0.0f) {
      test::modulate(param, std::vector(128, offset));
    }
    auto out = param.processARateParam(quantum)->getChannel(0)->span();
    for (int i = 0; i < 128; ++i) {
      const int frame = q * 128 + i;
      const double time = frame / static_cast<double>(rate);
      double expected = exponential ? 0.5 : -300.0;
      if (frame < 100) {
        expected = 10.0;
      } else if (frame < 102) {
        continue; // the start snaps to the frame grid
      } else if (time < middle) {
        expected = ramp(20.0, 5000.0, start, middle, time);
      } else if (time < end) {
        expected = ramp(5000.0, exponential ? 0.5 : -300.0, middle, end, time);
      }
      ASSERT_NEAR(out[i], expected + offset, 1e-6 * std::abs(expected) + 1e-3) << "frame " << frame;
    }
  }
  EXPECT_FLOAT_EQ(param.getValue(), exponential ? 0.5f : -300.0f);
}

INSTANTIATE_TEST_SUITE_P(LinearAndExponential, AudioParamRampTest, ::testing::Bool());

// The curves start and hand over inside quanta, and the last one runs for good.
TEST_F(AudioParamTest, ARateSetTargetFollowsTheFormulaOnEveryFrame) {
  const double rate = context->getSampleRate();
  constexpr int firstFrame = 100;
  constexpr int secondFrame = 1000;
  constexpr int jumpFrame = 2000;
  auto param = TestableAudioParam(10.0f, -10000.0f, 10000.0f, context);
  param.setTargetAtTime(5000.0f, firstFrame / rate, 0.01);
  param.setTargetAtTime(-300.0f, secondFrame / rate, 0.002);
  // Without a time constant the value jumps.
  param.setTargetAtTime(42.0f, jumpFrame / rate, 0.0);

  const auto approach = [&](double from, double target, int start, double tau, int frame) {
    return target + (from - target) * std::exp(-(frame - start) / rate / tau);
  };
  const double handover = approach(10.0, 5000.0, firstFrame, 0.01, secondFrame);
  for (int q = 0; q < 20; ++q) {
    const auto out =
        param.processARateParam(test::quantumAt(q * 128 / rate, rate, 128))->getChannel(0)->span();
    for (int i = 0; i < 128; ++i) {
      const int frame = q * 128 + i;
      double expected = 42.0;
      if (frame < firstFrame) {
        expected = 10.0;
      } else if (frame < secondFrame) {
        expected = approach(10.0, 5000.0, firstFrame, 0.01, frame);
      } else if (frame < jumpFrame) {
        expected = approach(handover, -300.0, secondFrame, 0.002, frame);
      }
      ASSERT_NEAR(out[i], expected, 1e-6 * std::abs(expected) + 1e-3) << "frame " << frame;
    }
  }
}

// The start snaps down to the first frame of the quantum, which is then before the exact start. A
// curve this steep overflows when extrapolated back to that frame.
TEST_F(AudioParamTest, SteepSetTargetHoldsTheStartValueUntilItsExactStart) {
  const double rate = context->getSampleRate();
  auto param = TestableAudioParam(10.0f, -10000.0f, 10000.0f, context);
  param.setTargetAtTime(5000.0f, 128.3 / rate, 1e-9);

  const auto out =
      param.processARateParam(test::quantumAt(128 / rate, rate, 128))->getChannel(0)->span();
  EXPECT_FLOAT_EQ(out[0], 10.0f);
  for (int i = 1; i < 128; ++i) {
    ASSERT_FLOAT_EQ(out[i], 5000.0f) << "frame " << i;
  }
}

// NOLINTEND

} // namespace audioapi
