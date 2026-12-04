#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/sources/AudioFileSourceNode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/types/NodeOptions.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <gtest/gtest.h>
#include <test/src/MockAudioEventHandlerRegistry.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

namespace {
void appendU16LE(std::vector<uint8_t> &bytes, uint16_t value) {
  bytes.push_back(static_cast<uint8_t>(value & 0xFF));
  bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void appendU32LE(std::vector<uint8_t> &bytes, uint32_t value) {
  bytes.push_back(static_cast<uint8_t>(value & 0xFF));
  bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
  bytes.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
  bytes.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
}

/// A mono 16-bit WAV of @p frameCount frames of a constant non-zero sample.
std::vector<uint8_t> makeTestWavPcm16Mono(uint32_t sampleRate, uint32_t frameCount) {
  constexpr uint16_t channels = 1;
  constexpr uint16_t bitsPerSample = 16;
  constexpr uint16_t bytesPerSample = bitsPerSample / 8;
  constexpr uint16_t blockAlign = channels * bytesPerSample;
  const uint32_t byteRate = sampleRate * blockAlign;

  const std::vector<int16_t> samples(frameCount, 8192);
  const uint32_t dataChunkSize = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
  const uint32_t riffChunkSize = 36 + dataChunkSize;

  std::vector<uint8_t> wav;
  wav.reserve(44 + dataChunkSize);

  wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
  appendU32LE(wav, riffChunkSize);
  wav.insert(wav.end(), {'W', 'A', 'V', 'E'});

  wav.insert(wav.end(), {'f', 'm', 't', ' '});
  appendU32LE(wav, 16);
  appendU16LE(wav, 1);
  appendU16LE(wav, channels);
  appendU32LE(wav, sampleRate);
  appendU32LE(wav, byteRate);
  appendU16LE(wav, blockAlign);
  appendU16LE(wav, bitsPerSample);

  wav.insert(wav.end(), {'d', 'a', 't', 'a'});
  appendU32LE(wav, dataChunkSize);

  const auto *sampleBytes = reinterpret_cast<const uint8_t *>(samples.data());
  wav.insert(wav.end(), sampleBytes, sampleBytes + dataChunkSize);

  return wav;
}

/// Exposes the render call the graph makes on the audio thread.
class TestableAudioFileSourceNode : public AudioFileSourceNode {
 public:
  using AudioFileSourceNode::AudioFileSourceNode;

  const DSPAudioBuffer *renderQuantum() {
    processNode(RENDER_QUANTUM_SIZE);
    return getOutputBuffer().get();
  }

  /// Leaves a non-zero signal in the output, so a render that writes nothing is visible.
  void fillOutput(float value) {
    const auto &output = getOutputBuffer();
    for (size_t channel = 0; channel < output->getNumberOfChannels(); ++channel) {
      for (size_t frame = 0; frame < output->getSize(); ++frame) {
        (*output->getChannel(channel))[frame] = value;
      }
    }
  }
};
} // namespace

class AudioFileSourceNodeTest : public ::testing::Test {
 protected:
  static constexpr int kSampleRate = 44100;
  static constexpr uint32_t kFileFrames = 4 * RENDER_QUANTUM_SIZE;
  std::shared_ptr<MockAudioEventHandlerRegistry> eventRegistry;
  std::shared_ptr<OfflineAudioContext> context;
  std::shared_ptr<AudioDestinationNode> destination;

  void SetUp() override {
    eventRegistry = std::make_shared<MockAudioEventHandlerRegistry>();
    context = std::make_shared<OfflineAudioContext>(2, 5 * kSampleRate, kSampleRate, eventRegistry);
    destination = std::make_shared<AudioDestinationNode>(context);
    context->initialize(destination.get());
  }

  std::shared_ptr<TestableAudioFileSourceNode> createFileSource() {
    AudioFileSourceOptions options;
    options.data = makeTestWavPcm16Mono(kSampleRate, kFileFrames);
    return std::make_shared<TestableAudioFileSourceNode>(context, options);
  }

  /// Renders until the source ends; the decoder fills its frame channel on its own thread.
  static void renderUntilEnded(TestableAudioFileSourceNode &fileSource) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!fileSource.hasEnded() && std::chrono::steady_clock::now() < deadline) {
      fileSource.renderQuantum();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

  static bool holdsDecoder(const AudioFileSourceNode &fileSource) {
    return fileSource.seekDecoderDaemon_ != nullptr || fileSource.frameReceiver_ != nullptr;
  }

  static std::weak_ptr<FrameReceiver> frameChannelOf(const AudioFileSourceNode &fileSource) {
    return fileSource.frameReceiver_;
  }

  /// The daemon shares the frame channel, so it expires once the disposer destroyed both.
  static bool waitUntilExpired(const std::weak_ptr<FrameReceiver> &frameChannel) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!frameChannel.expired() && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return frameChannel.expired();
  }
};

TEST_F(AudioFileSourceNodeTest, DisableReleasesTheDecoderAndItsFrameChannel) {
  auto fileSource = createFileSource();
  ASSERT_TRUE(holdsDecoder(*fileSource));
  const auto frameChannel = frameChannelOf(*fileSource);

  fileSource->disable();

  EXPECT_FALSE(holdsDecoder(*fileSource));
  EXPECT_TRUE(waitUntilExpired(frameChannel)) << "the frame channel outlived disable()";
}

/// A source that played to the end must not keep its decoder and frame channel
/// until the node itself is destroyed.
TEST_F(AudioFileSourceNodeTest, PlayingToTheEndReleasesTheDecoder) {
  auto fileSource = createFileSource();
  fileSource->start(0);

  renderUntilEnded(*fileSource);

  ASSERT_TRUE(fileSource->hasEnded());
  EXPECT_FALSE(holdsDecoder(*fileSource));
}

TEST_F(AudioFileSourceNodeTest, StartAfterTheEndRendersSilence) {
  auto fileSource = createFileSource();
  fileSource->start(0);
  renderUntilEnded(*fileSource);
  ASSERT_TRUE(fileSource->hasEnded());

  fileSource->start(0);
  fileSource->fillOutput(1.0f);
  const DSPAudioBuffer *out = fileSource->renderQuantum();

  ASSERT_NE(out, nullptr);
  for (size_t i = 0; i < RENDER_QUANTUM_SIZE; ++i) {
    EXPECT_FLOAT_EQ((*out->getChannel(0))[i], 0.0f);
  }
}

} // namespace audioapi

// NOLINTEND
