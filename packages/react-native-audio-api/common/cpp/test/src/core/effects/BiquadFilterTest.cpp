#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <test/src/core/effects/BiquadFilterChromium.h>
#include <test/src/core/effects/BiquadFilterTest.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <tuple>
#include <utility>
#include <vector>

namespace audioapi {

// NOLINTBEGIN

void BiquadFilterTest::expectCoefficientsNear(
    const BiquadFilterNode::FilterCoefficients &actual,
    const BiquadCoefficients &expected) {
  EXPECT_NEAR(actual.b0, expected.b0, tolerance);
  EXPECT_NEAR(actual.b1, expected.b1, tolerance);
  EXPECT_NEAR(actual.b2, expected.b2, tolerance);
  EXPECT_NEAR(actual.a1, expected.a1, tolerance);
  EXPECT_NEAR(actual.a2, expected.a2, tolerance);
}

void BiquadFilterTest::testLowpass(float frequency, float Q) {
  float normalizedFrequency = frequency / nyquistFrequency;
  auto coeffs =
      BiquadFilterNode::getLowpassCoefficients(normalizedFrequency, std::pow(10.0, 0.05 * Q));
  expectCoefficientsNear(coeffs, calculateLowpassCoefficients(normalizedFrequency, Q));
}

void BiquadFilterTest::testHighpass(float frequency, float Q) {
  float normalizedFrequency = frequency / nyquistFrequency;
  auto coeffs =
      BiquadFilterNode::getHighpassCoefficients(normalizedFrequency, std::pow(10.0, 0.05 * Q));
  expectCoefficientsNear(coeffs, calculateHighpassCoefficients(normalizedFrequency, Q));
}

void BiquadFilterTest::testBandpass(float frequency, float Q) {
  float normalizedFrequency = frequency / nyquistFrequency;
  auto coeffs = BiquadFilterNode::getBandpassCoefficients(normalizedFrequency, Q);
  expectCoefficientsNear(coeffs, calculateBandpassCoefficients(normalizedFrequency, Q));
}

void BiquadFilterTest::testNotch(float frequency, float Q) {
  float normalizedFrequency = frequency / nyquistFrequency;
  auto coeffs = BiquadFilterNode::getNotchCoefficients(normalizedFrequency, Q);
  expectCoefficientsNear(coeffs, calculateNotchCoefficients(normalizedFrequency, Q));
}

void BiquadFilterTest::testAllpass(float frequency, float Q) {
  float normalizedFrequency = frequency / nyquistFrequency;
  auto coeffs = BiquadFilterNode::getAllpassCoefficients(normalizedFrequency, Q);
  expectCoefficientsNear(coeffs, calculateAllpassCoefficients(normalizedFrequency, Q));
}

void BiquadFilterTest::testPeaking(float frequency, float Q, float gain) {
  float normalizedFrequency = frequency / nyquistFrequency;
  auto coeffs =
      BiquadFilterNode::getPeakingCoefficients(normalizedFrequency, Q, std::pow(10.0, gain / 40.0));
  expectCoefficientsNear(coeffs, calculatePeakingCoefficients(normalizedFrequency, Q, gain));
}

void BiquadFilterTest::testLowshelf(float frequency, float gain) {
  float normalizedFrequency = frequency / nyquistFrequency;
  auto coeffs =
      BiquadFilterNode::getLowshelfCoefficients(normalizedFrequency, std::pow(10.0, gain / 40.0));
  expectCoefficientsNear(coeffs, calculateLowshelfCoefficients(normalizedFrequency, gain));
}

void BiquadFilterTest::testHighshelf(float frequency, float gain) {
  float normalizedFrequency = frequency / nyquistFrequency;
  auto coeffs =
      BiquadFilterNode::getHighshelfCoefficients(normalizedFrequency, std::pow(10.0, gain / 40.0));
  expectCoefficientsNear(coeffs, calculateHighshelfCoefficients(normalizedFrequency, gain));
}

INSTANTIATE_TEST_SUITE_P(
    Frequencies,
    BiquadFilterFrequencyTest,
    ::testing::Values(
        0.0f,                       // 0 Hz - the filter should block all input signal
        10.0f,                      // very low frequency
        350.0f,                     // default
        nyquistFrequency - 0.0001f, // frequency near Nyquist
        nyquistFrequency));         // maximal frequency

INSTANTIATE_TEST_SUITE_P(
    QEdgeCases,
    BiquadFilterQTestLowpassHighpass,
    ::testing::Values(
        -770.63678f,  // min value for lowpass and highpass
        0.0f,         // default
        770.63678f)); // max value for lowpass and highpass

INSTANTIATE_TEST_SUITE_P(
    QEdgeCases,
    BiquadFilterQTestRestTypes, // bandpass, notch, allpass, peaking
    ::testing::Values(
        0.0f, // default and min value
        MOST_POSITIVE_SINGLE_FLOAT));

INSTANTIATE_TEST_SUITE_P(
    GainEdgeCases,
    BiquadFilterGainTest,
    ::testing::Values(
        -40.0f,
        0.0f, // default
        40.0f));

TEST_P(BiquadFilterFrequencyTest, TestLowpassCoefficients) {
  float frequency = GetParam();
  float Q = 1.0f;
  testLowpass(frequency, Q);
}

TEST_P(BiquadFilterFrequencyTest, TestHighpassCoefficients) {
  float frequency = GetParam();
  float Q = 1.0f;
  testHighpass(frequency, Q);
}

TEST_P(BiquadFilterFrequencyTest, TestBandpassCoefficients) {
  float frequency = GetParam();
  float Q = 1.0f;
  testBandpass(frequency, Q);
}

TEST_P(BiquadFilterFrequencyTest, TestNotchCoefficients) {
  float frequency = GetParam();
  float Q = 1.0f;
  testNotch(frequency, Q);
}

TEST_P(BiquadFilterFrequencyTest, TestAllpassCoefficients) {
  float frequency = GetParam();
  float Q = 1.0f;
  testAllpass(frequency, Q);
}

TEST_P(BiquadFilterFrequencyTest, TestPeakingCoefficients) {
  float frequency = GetParam();
  float Q = 1.0f;
  float gain = 2.0f;
  testPeaking(frequency, Q, gain);
}

TEST_P(BiquadFilterFrequencyTest, TestLowshelfCoefficients) {
  float frequency = GetParam();
  float gain = 2.0f;
  testLowshelf(frequency, gain);
}

TEST_P(BiquadFilterFrequencyTest, TestHighshelfCoefficients) {
  float frequency = GetParam();
  float gain = 2.0f;
  testHighshelf(frequency, gain);
}

TEST_P(BiquadFilterQTestLowpassHighpass, TestLowpassCoefficients) {
  float frequency = 1000.0f;
  float Q = GetParam();
  testLowpass(frequency, Q);
}

TEST_P(BiquadFilterQTestLowpassHighpass, TestHighpassCoefficients) {
  float frequency = 1000.0f;
  float Q = GetParam();
  testHighpass(frequency, Q);
}

TEST_P(BiquadFilterQTestRestTypes, TestBandpassCoefficients) {
  float frequency = 1000.0f;
  float Q = GetParam();
  testBandpass(frequency, Q);
}

TEST_P(BiquadFilterQTestRestTypes, TestNotchCoefficients) {
  float frequency = 1000.0f;
  float Q = GetParam();
  testNotch(frequency, Q);
}

TEST_P(BiquadFilterQTestRestTypes, TestAllpassCoefficients) {
  float frequency = 1000.0f;
  float Q = GetParam();
  testAllpass(frequency, Q);
}

TEST_P(BiquadFilterQTestRestTypes, TestPeakingCoefficients) {
  float frequency = 1000.0f;
  float Q = GetParam();
  float gain = 2.0f;
  testPeaking(frequency, Q, gain);
}

TEST_P(BiquadFilterGainTest, TestPeakingCoefficients) {
  float frequency = 1000.0f;
  float Q = 1.0f;
  float gain = GetParam();
  testPeaking(frequency, Q, gain);
}

TEST_P(BiquadFilterGainTest, TestLowshelfCoefficients) {
  float frequency = 1000.0f;
  float gain = GetParam();
  testLowshelf(frequency, gain);
}

TEST_P(BiquadFilterGainTest, TestHighshelfCoefficients) {
  float frequency = 1000.0f;
  float gain = GetParam();
  testHighshelf(frequency, gain);
}

TEST_F(BiquadFilterTest, GetFrequencyResponse) {
  auto node = BiquadFilterNode(context->getSampleRate(), BiquadFilterOptions());

  float frequency = 1000.0f;
  float Q = 1.0f;
  float normalizedFrequency = frequency / nyquistFrequency;

  node.frequencyParam_->setValue(frequency);
  node.QParam_->setValue(Q);
  auto coeffs = calculateLowpassCoefficients(normalizedFrequency, Q);

  std::vector<float> TestFrequencies = {
      -0.0001f,
      0.0f,
      0.0001f,
      0.25f * nyquistFrequency,
      0.5f * nyquistFrequency,
      0.75f * nyquistFrequency,
      nyquistFrequency - 0.1f,
      nyquistFrequency + 1.0f};

  std::vector<float> magResponseNode(TestFrequencies.size());
  std::vector<float> phaseResponseNode(TestFrequencies.size());
  std::vector<float> magResponseExpected(TestFrequencies.size());
  std::vector<float> phaseResponseExpected(TestFrequencies.size());

  node.getFrequencyResponse(
      TestFrequencies.data(),
      magResponseNode.data(),
      phaseResponseNode.data(),
      TestFrequencies.size(),
      BiquadFilterType::LOWPASS);
  getFrequencyResponse(
      coeffs, TestFrequencies, magResponseExpected, phaseResponseExpected, nyquistFrequency);

  for (size_t i = 0; i < TestFrequencies.size(); ++i) {
    float f = TestFrequencies[i];
    if (std::isnan(magResponseExpected[i])) {
      EXPECT_TRUE(std::isnan(magResponseNode[i])) << "Expected NaN at frequency " << f;
    } else {
      EXPECT_NEAR(magResponseNode[i], magResponseExpected[i], tolerance)
          << "Magnitude mismatch at " << f << " Hz";
    }

    if (std::isnan(phaseResponseExpected[i])) {
      EXPECT_TRUE(std::isnan(phaseResponseNode[i])) << "Expected NaN at frequency " << f;
    } else {
      EXPECT_NEAR(phaseResponseNode[i], phaseResponseExpected[i], tolerance)
          << "Phase mismatch at " << f << " Hz";
    }
  }
}

namespace {

class TestableBiquadFilterNode : public BiquadFilterNode {
 public:
  using BiquadFilterNode::BiquadFilterNode;
  using BiquadFilterNode::processNode;
};

struct SweepPoint {
  float frequency = 1000.0f;
  float detune = 0.0f;
  float Q = 2.0f;
};

BiquadCoefficients
expectedCoefficients(BiquadFilterType type, double frequency, double Q, double gain) {
  switch (type) {
    case BiquadFilterType::LOWPASS:
      return calculateLowpassCoefficients(frequency, Q);
    case BiquadFilterType::HIGHPASS:
      return calculateHighpassCoefficients(frequency, Q);
    case BiquadFilterType::BANDPASS:
      return calculateBandpassCoefficients(frequency, Q);
    case BiquadFilterType::LOWSHELF:
      return calculateLowshelfCoefficients(frequency, gain);
    case BiquadFilterType::HIGHSHELF:
      return calculateHighshelfCoefficients(frequency, gain);
    case BiquadFilterType::PEAKING:
      return calculatePeakingCoefficients(frequency, Q, gain);
    case BiquadFilterType::NOTCH:
      return calculateNotchCoefficients(frequency, Q);
    case BiquadFilterType::ALLPASS:
      return calculateAllpassCoefficients(frequency, Q);
  }
  return {};
}

} // namespace

/// Params: filter type; start and end of a sweep that lasts the whole render.
class BiquadFilterEdgeSweepTest
    : public BiquadFilterTest,
      public ::testing::WithParamInterface<
          std::tuple<BiquadFilterType, std::pair<SweepPoint, SweepPoint>>> {};

// WPT covers automation where the formulas hold; this is about the values they need an exception for.
TEST_P(BiquadFilterEdgeSweepTest, EveryFrameMatchesTheReference) {
  constexpr int quanta = 4;
  constexpr int totalFrames = quanta * RENDER_QUANTUM_SIZE;
  constexpr float gain = 6.0f;
  const auto [type, ends] = GetParam();
  const auto [from, to] = ends;
  BiquadFilterOptions options;
  options.type = type;
  options.gain = gain;
  TestableBiquadFilterNode node(static_cast<float>(sampleRate), options);

  const double endTime = static_cast<double>(totalFrames) / sampleRate;
  const auto ramp = [&](const std::shared_ptr<AudioParam> &param, float start, float end) {
    param->setValueAtTime(start, 0.0);
    param->linearRampToValueAtTime(end, endTime);
  };
  ramp(node.getFrequencyParam(), from.frequency, to.frequency);
  ramp(node.getDetuneParam(), from.detune, to.detune);
  ramp(node.getQParam(), from.Q, to.Q);

  double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  for (int q = 0; q < quanta; ++q) {
    auto buffer = node.getOutputBuffer()->getChannel(0)->span();
    std::vector<float> input(RENDER_QUANTUM_SIZE);
    for (int i = 0; i < RENDER_QUANTUM_SIZE; ++i) {
      const int frame = q * RENDER_QUANTUM_SIZE + i;
      input[i] = static_cast<float>(std::sin(0.15 * frame));
      buffer[i] = input[i];
    }
    node.processNode(
        test::quantumAt(static_cast<double>(q * RENDER_QUANTUM_SIZE) / sampleRate, sampleRate));

    for (int i = 0; i < RENDER_QUANTUM_SIZE; ++i) {
      const int frame = q * RENDER_QUANTUM_SIZE + i;
      const double t = static_cast<double>(frame) / totalFrames;
      const double detune = std::lerp(from.detune, to.detune, t);
      const double frequency =
          std::lerp(from.frequency, to.frequency, t) * std::pow(2.0, detune / 1200.0);
      const auto k = expectedCoefficients(
          type,
          std::clamp(frequency / nyquistFrequency, 0.0, 1.0),
          std::lerp(from.Q, to.Q, t),
          gain);
      const double x = input[i];
      const double y = k.b0 * x + k.b1 * x1 + k.b2 * x2 - k.a1 * y1 - k.a2 * y2;
      x2 = x1;
      x1 = x;
      y2 = y1;
      y1 = y;
      ASSERT_NEAR(buffer[i], y, 1e-4) << "frame " << frame;
    }
  }
}

INSTANTIATE_TEST_SUITE_P(
    TypesAndSweeps,
    BiquadFilterEdgeSweepTest,
    ::testing::Combine(
        ::testing::Values(
            BiquadFilterType::LOWPASS,
            BiquadFilterType::HIGHPASS,
            BiquadFilterType::BANDPASS,
            BiquadFilterType::LOWSHELF,
            BiquadFilterType::HIGHSHELF,
            BiquadFilterType::PEAKING,
            BiquadFilterType::NOTCH,
            BiquadFilterType::ALLPASS),
        ::testing::Values(
            // From 0 Hz to past Nyquist.
            std::pair{
                SweepPoint{.frequency = 0.0f},
                SweepPoint{.frequency = 15000.0f, .detune = 2400.0f}},
            // Q through 0 to a negative value.
            std::pair{SweepPoint{}, SweepPoint{.Q = -2.0f}})));

/// Regression test for a cutoff that jumped only at the start of the next quantum.
TEST_F(BiquadFilterTest, ParamsTakeEffectInsideTheQuantum) {
  constexpr int jumpFrame = 40;
  BiquadFilterOptions options;
  options.type = BiquadFilterType::LOWPASS;
  options.frequency = 0.0f;
  TestableBiquadFilterNode node(static_cast<float>(sampleRate), options);
  node.getFrequencyParam()->setValueAtTime(
      nyquistFrequency, static_cast<double>(jumpFrame) / sampleRate);
  const auto output = node.getOutputBuffer();
  for (size_t ch = 0; ch < output->getNumberOfChannels(); ++ch) {
    std::ranges::fill(output->getChannel(ch)->span(), 1.0f);
  }

  node.processNode(test::quantumAt(0.0, sampleRate));

  // At 0 Hz a lowpass blocks everything, at Nyquist it passes everything.
  for (size_t ch = 0; ch < output->getNumberOfChannels(); ++ch) {
    for (int i = 0; i < RENDER_QUANTUM_SIZE; ++i) {
      ASSERT_FLOAT_EQ(output->getChannel(ch)->span()[i], i < jumpFrame ? 0.0f : 1.0f)
          << "channel " << ch << " frame " << i;
    }
  }
}

} // namespace audioapi

// NOLINTEND
