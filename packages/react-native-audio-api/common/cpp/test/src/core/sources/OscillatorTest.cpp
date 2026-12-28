#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/effects/PeriodicWave.h>
#include <audioapi/core/sources/OscillatorNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/utils/AudioThreadAllocationGuard.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace audioapi {

// NOLINTBEGIN

class OscillatorTest : public ::testing::Test {
 protected:
  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  static constexpr int sampleRate = 44100;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context = std::make_shared<OfflineAudioContext>(2, 5 * sampleRate, sampleRate, eventDispatcher);
  }
};

TEST_F(OscillatorTest, OscillatorRendersMonoRegardlessOfChannelCountAttribute) {
  // Spec: the oscillator output is a single channel while `channelCount`
  // keeps its default of 2 and stays settable; it only describes input mixing.
  auto osc = std::make_shared<OscillatorNode>(context, OscillatorOptions());
  EXPECT_EQ(osc->getOutputBuffer()->getNumberOfChannels(), 1u);
  EXPECT_EQ(osc->getOutputChannelNumber(), 1u);
  EXPECT_EQ(osc->getChannelCount(), 2u);

  osc->setChannelCount(4);
  EXPECT_EQ(osc->getChannelCount(), 4u);
  EXPECT_EQ(osc->getOutputChannelNumber(), 1u);
}

// JS may release a custom wave before the audio thread replaces it, leaving the swap with the wave's
// last reference: the disposer must free its tables, not the audio thread.
class OscillatorWaveSwapTest : public OscillatorTest {
 protected:
  std::shared_ptr<OscillatorNode> oscillatorOwningTheOnlyCustomWave() {
    OscillatorOptions options;
    options.type = OscillatorType::CUSTOM;
    options.periodicWave =
        std::make_shared<PeriodicWave>(sampleRate, OscillatorType::SQUARE, false);
    return std::make_shared<OscillatorNode>(context, options);
  }

  void SetUp() override {
    if (!AudioThreadAllocationGuard::isEnabled()) {
      GTEST_SKIP() << "allocation tracking is off under sanitizers";
    }
    OscillatorTest::SetUp();
  }
};

TEST_F(OscillatorWaveSwapTest, ReplacingAPeriodicWaveFreesNothingOnTheAudioThread) {
  auto oscillator = oscillatorOwningTheOnlyCustomWave();
  auto replacement = std::make_shared<PeriodicWave>(sampleRate, OscillatorType::SAWTOOTH, false);

  size_t violations = 0;
  {
    AudioThreadAllocationGuard::Scope guard;
    oscillator->setPeriodicWave(std::move(replacement), *context->getDisposer());
    violations = guard.allocationViolations();
  }
  EXPECT_EQ(violations, 0u);
}

TEST_F(OscillatorWaveSwapTest, SwitchingAwayFromACustomWaveFreesNothingOnTheAudioThread) {
  auto oscillator = oscillatorOwningTheOnlyCustomWave();
  auto sine = context->getBasicWaveForm(OscillatorType::SINE);

  size_t violations = 0;
  {
    AudioThreadAllocationGuard::Scope guard;
    oscillator->setType(OscillatorType::SINE, std::move(sine), *context->getDisposer());
    violations = guard.allocationViolations();
  }
  EXPECT_EQ(violations, 0u);
}

TEST_F(OscillatorTest, OscillatorCanBeCreated) {
  auto osc = std::make_shared<OscillatorNode>(context, OscillatorOptions());
  ASSERT_NE(osc, nullptr);
}

class TestableOscillatorNode : public OscillatorNode {
 public:
  explicit TestableOscillatorNode(std::shared_ptr<BaseAudioContext> context)
      : OscillatorNode(context, OscillatorOptions()) {}

  void processNode(const RenderQuantum &quantum) override {
    OscillatorNode::processNode(quantum);
  }
};

namespace {

constexpr int kQuantumFrames = 128;
// Table interpolation error of a 440-880 Hz sine; the same order as the WPT osc thresholds.
constexpr float kSineTolerance = 1e-4f;

/// Ideal sine that starts at `startFrame` with zero phase, the phase advancing after each sample
/// by the frequency at that frame.
std::vector<float>
referenceSine(int startFrame, float sampleRate, const std::function<float(int)> &frequencyAtFrame) {
  std::vector<float> expected(kQuantumFrames, 0.0f);
  double cycles = 0.0;
  for (int frame = startFrame; frame < kQuantumFrames; ++frame) {
    expected[frame] = static_cast<float>(std::sin(2.0 * M_PI * cycles));
    cycles += frequencyAtFrame(frame) / sampleRate;
  }
  return expected;
}

} // namespace

class OscillatorStartInsideQuantumTest : public OscillatorTest,
                                         public ::testing::WithParamInterface<int> {};

TEST_P(OscillatorStartInsideQuantumTest, RendersFromStartFrameToQuantumEnd) {
  const int startFrame = GetParam();
  TestableOscillatorNode osc(context);
  osc.start(static_cast<double>(startFrame) / sampleRate);

  osc.processNode(test::nextQuantumOf(*context, kQuantumFrames));

  const auto expected = referenceSine(
      startFrame, sampleRate, [](int) { return OscillatorOptions::kDefaultFrequency; });
  auto output = osc.getOutputBuffer()->getChannel(0)->span();
  for (int frame = 0; frame < kQuantumFrames; ++frame) {
    ASSERT_NEAR(output[frame], expected[frame], kSineTolerance) << "frame " << frame;
  }
}

INSTANTIATE_TEST_SUITE_P(
    StartFrames,
    OscillatorStartInsideQuantumTest,
    ::testing::Values(0, 40, 100, 127));

TEST_F(OscillatorTest, FrequencyAutomationIsNotShiftedByStartOffset) {
  constexpr int startFrame = 32;
  constexpr int stepFrame = 64;
  constexpr float stepFrequency = 880.0f;
  TestableOscillatorNode osc(context);
  osc.getFrequencyParam()->setValueAtTime(
      stepFrequency, static_cast<double>(stepFrame) / sampleRate);
  osc.start(static_cast<double>(startFrame) / sampleRate);

  osc.processNode(test::nextQuantumOf(*context, kQuantumFrames));

  const auto expected = referenceSine(startFrame, sampleRate, [](int frame) {
    return frame < stepFrame ? OscillatorOptions::kDefaultFrequency : stepFrequency;
  });
  auto output = osc.getOutputBuffer()->getChannel(0)->span();
  for (int frame = 0; frame < kQuantumFrames; ++frame) {
    ASSERT_NEAR(output[frame], expected[frame], kSineTolerance) << "frame " << frame;
  }
}

// Wraps the phase past both ends of the table, over many quanta.
TEST_F(OscillatorTest, NegativeFrequencyMirrorsPositive) {
  TestableOscillatorNode forward(context);
  TestableOscillatorNode backward(context);
  forward.getFrequencyParam()->setValue(5000.0f);
  backward.getFrequencyParam()->setValue(-5000.0f);
  forward.start(0.0);
  backward.start(0.0);

  DSPAudioBuffer clock(kQuantumFrames, 2, sampleRate);
  for (int q = 0; q < 50; ++q) {
    const auto quantum = test::nextQuantumOf(*context, kQuantumFrames);
    forward.processNode(quantum);
    backward.processNode(quantum);
    context->processGraph(&clock, kQuantumFrames);

    auto up = forward.getOutputBuffer()->getChannel(0)->span();
    auto down = backward.getOutputBuffer()->getChannel(0)->span();
    for (int frame = 0; frame < kQuantumFrames; ++frame) {
      const double cycles = 5000.0 * (q * kQuantumFrames + frame) / sampleRate;
      ASSERT_NEAR(up[frame], std::sin(2.0 * M_PI * cycles), 1e-3) << q << ":" << frame;
      ASSERT_NEAR(up[frame], -down[frame], 1e-3) << q << ":" << frame;
    }
  }
}

// A wave keeps the rate of the context that made it, so here one sample can step over two tables.
// Too high for the wave, that part is silent, but it must leave the phase usable for what follows.
TEST_F(OscillatorTest, StepsLongerThanTheTableKeepThePhaseWrapped) {
  constexpr float waveSampleRate = 8000.0f;
  constexpr float audibleFrequency = 440.0f;
  // Long enough for a phase that is not fully wrapped to leave the int range.
  constexpr int silentQuanta = 9000;
  TestableOscillatorNode osc(context);
  osc.setPeriodicWave(
      std::make_shared<PeriodicWave>(waveSampleRate, OscillatorType::SINE, false),
      *context->getDisposer());
  osc.start(0.0);

  auto render = [&](int q) {
    osc.processNode(
        {.startFrame = static_cast<size_t>(q) * kQuantumFrames,
         .startTime = static_cast<double>(q) * kQuantumFrames / sampleRate,
         .frames = kQuantumFrames});
  };
  osc.getFrequencyParam()->setValue(2.125f * waveSampleRate);
  for (int q = 0; q < silentQuanta; ++q) {
    render(q);
  }
  osc.getFrequencyParam()->setValue(audibleFrequency);
  render(silentQuanta);

  auto output = osc.getOutputBuffer()->getChannel(0)->span();
  EXPECT_GT(*std::ranges::max_element(output), 0.9f);
  // Holds for a sine of this frequency at any phase.
  const double step = 2.0 * std::cos(2.0 * M_PI * audibleFrequency / waveSampleRate);
  for (int frame = 1; frame < kQuantumFrames - 1; ++frame) {
    ASSERT_NEAR(output[frame - 1] + output[frame + 1], step * output[frame], 1e-3)
        << "frame " << frame;
  }
}

// Regression tests for #1080 off-by-one in createBandLimitedTables silences high frequencies

TEST(PeriodicWaveBandLimiting, SineWaveAtLowFrequencyProducesAudio) {
  PeriodicWave wave(24000.0f, OscillatorType::SINE, false);
  const float phase = static_cast<float>(wave.getPeriodicWaveSize()) / 4.0f;
  WaveTableSource tables{};
  wave.selectWaveTables(440.0f, tables);
  float sample = wave.getSample(tables, phase, 440.0f * wave.getScale());
  EXPECT_GT(std::abs(sample), 0.5f);
}

TEST(PeriodicWaveBandLimiting, SineWaveAtHighFrequencyProducesAudio) {
  PeriodicWave wave(24000.0f, OscillatorType::SINE, false);
  const float phase = static_cast<float>(wave.getPeriodicWaveSize()) / 4.0f;
  WaveTableSource tables{};
  wave.selectWaveTables(10000.0f, tables);
  float sample = wave.getSample(tables, phase, 10000.0f * wave.getScale());
  EXPECT_GT(std::abs(sample), 0.1f);
}

// Negative frequencies must:
// 1) select interpolation via |phaseIncrement| (not the signed value)
// 2) accumulate phase in double with floor-wrap (Chromium) so +/- stay
//    phase-accurate — float wrap drifts enough near zero-crossings to fail WPT.
TEST(PeriodicWaveInterpolation, NegativeFrequencyMatchesMathSine) {
  constexpr float sampleRate = 44100.0f;
  // Same absoluteThreshold as WPT osc-basic-waveform Test 0/1.
  constexpr float absThreshold = 1.8045e-5f;
  PeriodicWave wave(sampleRate, OscillatorType::SINE, false);

  const double tableSize = static_cast<double>(wave.getPeriodicWaveSize());
  const double invTableSize = 1.0 / tableSize;
  const float tableScale = wave.getScale();

  auto maxErrorFor = [&](float freqHz) {
    const float phaseInc = freqHz * tableScale;
    WaveTableSource tables{};
    wave.selectWaveTables(freqHz, tables);
    const double omega = 2.0 * M_PI * static_cast<double>(freqHz) / sampleRate;
    double phase = 0.0;
    float maxAbsError = 0.0f;
    for (int i = 0; i < 256; ++i) {
      const float actual = wave.getSample(tables, phase, phaseInc);
      const float expected = static_cast<float>(std::sin(omega * static_cast<double>(i)));
      maxAbsError = std::max(maxAbsError, std::abs(actual - expected));
      phase += static_cast<double>(phaseInc);
      phase -= std::floor(phase * invTableSize) * tableSize;
    }
    return maxAbsError;
  };

  const float errPos = maxErrorFor(100.0f);
  const float errNeg = maxErrorFor(-100.0f);
  EXPECT_LT(errPos, absThreshold) << "positive 100 Hz max abs error " << errPos;
  EXPECT_LT(errNeg, absThreshold) << "negative 100 Hz max abs error " << errNeg;
  EXPECT_NEAR(errPos, errNeg, 5e-6f) << "pos/neg should stay similarly accurate";
}

// A step over several tables at once can leave the phase negative until the end of the quantum.
TEST(PeriodicWaveInterpolation, NegativePhaseMatchesWrappedPhase) {
  PeriodicWave wave(44100.0f, OscillatorType::SAWTOOTH, false);
  WaveTableSource tables{};
  wave.selectWaveTables(440.0f, tables);
  const int tableSize = wave.getPeriodicWaveSize();

  // One per interpolation method: 5-point, 3-point and linear.
  for (const float phaseIncrement : {0.1f, 0.2f, 1.0f}) {
    for (int i = 0; i < tableSize; ++i) {
      const double phase = i + 0.25;
      ASSERT_FLOAT_EQ(
          wave.getSample(tables, phase - 2.0 * tableSize, phaseIncrement),
          wave.getSample(tables, phase, phaseIncrement))
          << "phase " << phase << ", increment " << phaseIncrement;
    }
  }
}

// NOLINTEND

} // namespace audioapi
