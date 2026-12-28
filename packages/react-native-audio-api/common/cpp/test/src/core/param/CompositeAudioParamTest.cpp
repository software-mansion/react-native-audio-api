#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/param/CompositeAudioParam.hpp>
#include <audioapi/core/utils/Constants.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <cmath>
#include <memory>

namespace audioapi {

// NOLINTBEGIN

namespace {

float combineProduct(float a, float b) {
  return a * b;
}

float combineAmplitude(float a, float b) {
  return a * std::abs(b);
}

} // namespace

class CompositeAudioParamTest : public ::testing::Test {
 protected:
  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  static constexpr int sampleRate = 44100;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context = std::make_shared<OfflineAudioContext>(2, 5 * sampleRate, sampleRate, eventDispatcher);
  }

  std::shared_ptr<AudioParam> makeParam(float value) {
    return std::make_shared<AudioParam>(value, -100.0f, 100.0f, context->getSampleRate());
  }
};

// --- Combine correctness ---

TEST_F(CompositeAudioParamTest, KRateCombine) {
  auto composite = std::make_shared<CompositeAudioParam<combineProduct>>(
      -1000.0f, 1000.0f, context->getSampleRate(), makeParam(3.0f), makeParam(4.0f));

  EXPECT_FLOAT_EQ(
      composite->processKRateParam(test::quantumAt(0.0, context->getSampleRate())), 12.0f);
}

TEST_F(CompositeAudioParamTest, ARateCombine) {
  auto composite = std::make_shared<CompositeAudioParam<combineProduct>>(
      -1000.0f, 1000.0f, context->getSampleRate(), makeParam(3.0f), makeParam(4.0f));

  auto out = composite->processARateParam(test::quantumAt(0.0, context->getSampleRate(), 8))
                 ->getChannel(0)
                 ->span();
  for (int i = 0; i < 8; ++i) {
    EXPECT_FLOAT_EQ(out[i], 12.0f);
  }
}

TEST_F(CompositeAudioParamTest, AmplitudeUsesAbsoluteValue) {
  auto composite = std::make_shared<CompositeAudioParam<combineAmplitude>>(
      -1000.0f, 1000.0f, context->getSampleRate(), makeParam(2.0f), makeParam(-3.0f));

  EXPECT_FLOAT_EQ(
      composite->processKRateParam(test::quantumAt(0.0, context->getSampleRate())), 6.0f);
}

// --- Nominal-range clamping ---

TEST_F(CompositeAudioParamTest, ClampsToNominalRange) {
  auto composite = std::make_shared<CompositeAudioParam<combineProduct>>(
      0.0f, 10.0f, context->getSampleRate(), makeParam(3.0f), makeParam(4.0f));

  EXPECT_FLOAT_EQ(
      composite->processKRateParam(test::quantumAt(0.0, context->getSampleRate())), 10.0f);

  auto out = composite->processARateParam(test::quantumAt(1.0, context->getSampleRate(), 4))
                 ->getChannel(0)
                 ->span();
  for (int i = 0; i < 4; ++i) {
    EXPECT_FLOAT_EQ(out[i], 10.0f);
  }
}

// A NaN here would get past the clamp and stay in an oscillator's phase, a filter's state or a
// buffer's read position for good.
TEST(ApplyDetune, ZeroStaysZeroWhenTheMultiplierOverflows) {
  const float maxDetune = CENTS_PER_OCTAVE * LOG2_MOST_POSITIVE_SINGLE_FLOAT;
  ASSERT_TRUE(std::isinf(applyDetune(1.0f, maxDetune)));
  EXPECT_EQ(applyDetune(0.0f, maxDetune), 0.0f);
}

// A buffer at half speed and an octave up has a rate of 1, which plays without interpolation.
TEST(ApplyDetune, OctavesAreExact) {
  EXPECT_EQ(applyDetune(0.5f, 1200.0f), 1.0f);
  EXPECT_EQ(applyDetune(1.0f, -2400.0f), 0.25f);
}

// --- Idempotency and child cache sharing ---

// Children can be processed (directly or via the composite) in any order and
// still share the per-quantum cache: modulation is consumed exactly once.
TEST_F(CompositeAudioParamTest, ChildrenProcessedInAnyOrderShareCache) {
  auto a = makeParam(2.0f);
  auto b = makeParam(5.0f);
  auto composite = std::make_shared<CompositeAudioParam<combineProduct>>(
      -1000.0f, 1000.0f, context->getSampleRate(), a, b);

  // Inject BridgeNode-style modulation into child a.
  a->getInputBuffer()->getChannel(0)->span()[0] = 1.0f;
  a->markModulated();

  EXPECT_FLOAT_EQ(
      composite->processKRateParam(test::quantumAt(0.0, context->getSampleRate())), 15.0f);

  EXPECT_FLOAT_EQ(a->processKRateParam(test::quantumAt(0.0, context->getSampleRate())), 3.0f);
  EXPECT_FLOAT_EQ(b->processKRateParam(test::quantumAt(0.0, context->getSampleRate())), 5.0f);
  EXPECT_FLOAT_EQ(a->getInputBuffer()->getChannel(0)->span()[0], 0.0f);
}

TEST_F(CompositeAudioParamTest, KRateIsIdempotent) {
  auto a = makeParam(2.0f);
  auto b = makeParam(5.0f);
  auto composite = std::make_shared<CompositeAudioParam<combineProduct>>(
      -1000.0f, 1000.0f, context->getSampleRate(), a, b);

  a->getInputBuffer()->getChannel(0)->span()[0] = 1.0f;
  a->markModulated();
  // Repeat call - cache hit, modulation not re-consumed.
  EXPECT_FLOAT_EQ(
      composite->processKRateParam(test::quantumAt(0.0, context->getSampleRate())), 15.0f);
  EXPECT_FLOAT_EQ(
      composite->processKRateParam(test::quantumAt(0.0, context->getSampleRate())), 15.0f);
}

TEST_F(CompositeAudioParamTest, ARateIsIdempotent) {
  auto a = makeParam(2.0f);
  auto b = makeParam(5.0f);
  auto composite = std::make_shared<CompositeAudioParam<combineProduct>>(
      -1000.0f, 1000.0f, context->getSampleRate(), a, b);

  a->markModulated();
  auto aInput = a->getInputBuffer()->getChannel(0)->span();
  for (int i = 0; i < 4; ++i) {
    aInput[i] = 1.0f;
  }

  auto out1 = composite->processARateParam(test::quantumAt(0.0, context->getSampleRate(), 4))
                  ->getChannel(0)
                  ->span();
  EXPECT_FLOAT_EQ(out1[0], 15.0f);

  auto out2 = composite->processARateParam(test::quantumAt(0.0, context->getSampleRate(), 4))
                  ->getChannel(0)
                  ->span();
  EXPECT_FLOAT_EQ(out2[0], 15.0f);
}

TEST_F(CompositeAudioParamTest, ARateFollowsChildrenInAndOutOfASettledState) {
  constexpr int frames = 8;
  const float rate = context->getSampleRate();
  auto a = makeParam(2.0f);
  auto b = makeParam(5.0f);
  auto composite =
      std::make_shared<CompositeAudioParam<combineProduct>>(-1000.0f, 1000.0f, rate, a, b);
  auto render = [&](int quantum) {
    return composite->processARateParam(test::quantumAt(quantum * frames / rate, rate, frames))
        ->getChannel(0)
        ->span();
  };

  EXPECT_FLOAT_EQ(render(0)[frames - 1], 10.0f);

  auto modulation = b->getInputBuffer()->getChannel(0)->span();
  for (int i = 0; i < frames; ++i) {
    modulation[i] = static_cast<float>(i);
  }
  b->markModulated();
  auto modulated = render(1);
  for (int i = 0; i < frames; ++i) {
    EXPECT_FLOAT_EQ(modulated[i], 2.0f * (5.0f + i)) << "frame " << i;
  }

  EXPECT_FLOAT_EQ(render(2)[frames - 1], 10.0f) << "modulation must not outlive its quantum";

  a->setValueAtTime(3.0f, (3 * frames + 4) / static_cast<double>(rate));
  auto stepped = render(3);
  EXPECT_FLOAT_EQ(stepped[3], 10.0f);
  EXPECT_FLOAT_EQ(stepped[4], 15.0f);
  EXPECT_FLOAT_EQ(render(4)[0], 15.0f);
}

// NOLINTEND

} // namespace audioapi
