#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/analysis/AnalyserNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>

#include <memory>

namespace audioapi::test {

// TODO: replace this testcase with more meaningful ones.
TEST(AnalyserNodeTest, TrivialConstruct) {
  auto eventDispatcher = std::make_shared<MockEventDispatcher>();
  constexpr size_t LENGTH = 128;
  constexpr float SAMPLE_RATE = 44100.0f;
  auto context = std::make_shared<OfflineAudioContext>(2, LENGTH, SAMPLE_RATE, eventDispatcher);
  AnalyserNode analyser(context->getSampleRate(), AnalyserOptions{});
  EXPECT_EQ(analyser.getFFTSize(), AnalyserOptions::kDefaultFftSize);
}

} // namespace audioapi::test
