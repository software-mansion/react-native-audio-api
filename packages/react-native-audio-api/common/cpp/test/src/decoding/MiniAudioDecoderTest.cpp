#include <audioapi/decoding/backends/MiniAudioDecoder.h>
#include <audioapi/encoding/AdtsHeader.h>
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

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

// NOLINTEND
