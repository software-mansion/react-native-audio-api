#include <audioapi/decoding/backends/MiniAudioDecoder.h>
#include <audioapi/encoding/utils/AdtsHeader.h>
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace audioapi;

// NOLINTBEGIN

namespace {

/// MPEG-4 sampling frequency index of 48 kHz.
constexpr uint8_t kSamplingFrequencyIndex = 3;
/// MPEG-1 Layer III, 128 kb/s, 44.1 kHz, mono: 144 * 128000 / 44100 bytes per frame.
constexpr std::array<uint8_t, 4> kMp3FrameHeader = {0xFF, 0xFB, 0x90, 0xC4};
constexpr size_t kMp3FrameBytes = 417;
constexpr int kMp3Frames = 8;

/// One ADTS frame whose payload happens to hold MPEG audio frames, as real AAC data does here
/// and there. ADTS shares the MPEG audio sync word, so an MP3 reader that skips the ADTS header
/// as junk resyncs on them and decodes the file as MP3.
decoding::EncodedBytes adtsStream(int channelCount) {
  const size_t payloadBytes = kMp3FrameBytes * kMp3Frames;
  const auto header = *adts::makeHeader(kSamplingFrequencyIndex, channelCount, payloadBytes);
  decoding::EncodedBytes bytes(header.begin(), header.end());
  for (int frame = 0; frame < kMp3Frames; ++frame) {
    bytes.insert(bytes.end(), kMp3FrameHeader.begin(), kMp3FrameHeader.end());
    bytes.insert(bytes.end(), kMp3FrameBytes - kMp3FrameHeader.size(), 0);
  }
  return bytes;
}

class MiniAudioDecoderAdtsTest : public ::testing::TestWithParam<int> {};

} // namespace

/// Left to the platform AAC decoder, which the factory tries next on Android.
TEST_P(MiniAudioDecoderAdtsTest, RefusesAdtsInMemory) {
  decoding::miniaudio::MiniAudioDecoder decoder;
  auto result = decoder.open(decoding::EncodedMemorySource{.data = adtsStream(GetParam())});
  EXPECT_TRUE(result.is_err());
  EXPECT_FALSE(decoder.isOpen());
}

TEST_P(MiniAudioDecoderAdtsTest, RefusesAdtsFile) {
  const std::string path =
      ::testing::TempDir() + "miniaudio-adts-" + std::to_string(GetParam()) + ".aac";
  const auto bytes = adtsStream(GetParam());
  std::ofstream file(path, std::ios::binary);
  file.write(
      reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  file.close();
  ASSERT_TRUE(file) << "could not write " << path;

  decoding::miniaudio::MiniAudioDecoder decoder;
  auto result = decoder.open(decoding::LocalFileSource{.path = path});
  EXPECT_TRUE(result.is_err());
  EXPECT_FALSE(decoder.isOpen());
  std::filesystem::remove(path);
}

INSTANTIATE_TEST_SUITE_P(OneToSixChannels, MiniAudioDecoderAdtsTest, ::testing::Range(1, 7));

namespace {

void appendLe(decoding::EncodedBytes &out, uint32_t value, int byteCount) {
  for (int byte = 0; byte < byteCount; ++byte) {
    out.push_back(static_cast<uint8_t>(value >> (byte * 8)));
  }
}

/// A float WAVE_FORMAT_EXTENSIBLE file with no channel mask, as the Android writer makes past 7.1,
/// whose channel c holds (c + 1) / 64 in every frame.
decoding::EncodedBytes unassignedChannelsWav(int channelCount, int frames) {
  const uint32_t blockAlign = channelCount * sizeof(float);
  const uint32_t dataBytes = blockAlign * frames;
  decoding::EncodedBytes bytes;
  bytes.insert(bytes.end(), {'R', 'I', 'F', 'F'});
  appendLe(bytes, 60 + dataBytes, 4);
  bytes.insert(bytes.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
  appendLe(bytes, 40, 4);
  appendLe(bytes, 0xFFFE, 2); // WAVE_FORMAT_EXTENSIBLE
  appendLe(bytes, channelCount, 2);
  appendLe(bytes, 48000, 4);
  appendLe(bytes, 48000 * blockAlign, 4);
  appendLe(bytes, blockAlign, 2);
  appendLe(bytes, 32, 2);
  appendLe(bytes, 22, 2);
  appendLe(bytes, 32, 2);
  appendLe(bytes, 0, 4); // no channel mask
  appendLe(bytes, 3, 2); // IEEE float sub-format
  bytes.insert(
      bytes.end(),
      {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71});
  bytes.insert(bytes.end(), {'d', 'a', 't', 'a'});
  appendLe(bytes, dataBytes, 4);
  for (int frame = 0; frame < frames; ++frame) {
    for (int channel = 0; channel < channelCount; ++channel) {
      const float sample = static_cast<float>(channel + 1) / 64.0F;
      const auto *raw = reinterpret_cast<const uint8_t *>(&sample);
      bytes.insert(bytes.end(), raw, raw + sizeof(float));
    }
  }
  return bytes;
}

class MiniAudioDecoderWideWavTest : public ::testing::TestWithParam<int> {};

} // namespace

/// Channels past 7.1 name no speakers, so they must come back as they were written, unmixed.
TEST_P(MiniAudioDecoderWideWavTest, KeepsUnassignedChannelsInIndexOrder) {
  const int channelCount = GetParam();
  constexpr int frames = 64;
  decoding::miniaudio::MiniAudioDecoder decoder;
  auto result = decoder.open(
      decoding::EncodedMemorySource{.data = unassignedChannelsWav(channelCount, frames)});
  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  ASSERT_EQ(decoder.outputChannels(), channelCount);

  std::vector<float> interleaved(static_cast<size_t>(frames) * channelCount);
  ASSERT_EQ(decoder.readPcmFrames(interleaved.data(), frames), static_cast<size_t>(frames));
  for (int channel = 0; channel < channelCount; ++channel) {
    EXPECT_FLOAT_EQ(interleaved[channel], static_cast<float>(channel + 1) / 64.0F)
        << "channel " << channel;
  }
}

INSTANTIATE_TEST_SUITE_P(PastSevenOne, MiniAudioDecoderWideWavTest, ::testing::Values(9, 16, 32));

// NOLINTEND
