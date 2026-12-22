#include <audioapi/decoding/AudioDecoding.h>
#include <audioapi/libs/miniaudio/miniaudio.h>
#include <gtest/gtest.h>
#include <test/src/utils/TestWavFile.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace audioapi::decoding {

// NOLINTBEGIN

namespace {

constexpr ma_uint32 sampleRate = 48000;
constexpr ma_uint32 channelCount = 1;
constexpr float expectedWavDurationSeconds = 0.5F;

std::string testFilePath(const std::string &name) {
  return ::testing::TempDir() + name;
}

void removeFile(const std::string &path) {
  std::remove(path.c_str());
}

void writeWavFile(const std::string &path, const std::vector<float> &frames) {
  test::writeFloatWavFile(path, frames, sampleRate, channelCount);
}

std::vector<uint8_t> readFileBytes(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  EXPECT_TRUE(input.is_open());
  return std::vector<uint8_t>(
      std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::string writeDurationWavFile(const std::string &name) {
  const std::string path = testFilePath(name);
  removeFile(path);
  writeWavFile(path, std::vector<float>(sampleRate / 2, 0.25F));
  return path;
}

void expectDurationNear(const AudioDurationResult &result) {
  if (result.is_err()) {
    FAIL() << result.unwrap_err();
  }
  EXPECT_NEAR(result.unwrap(), expectedWavDurationSeconds, 0.001F);
}

} // namespace

TEST(AudioDecodingTest, ValidatesDurationMetadata) {
  EXPECT_TRUE(isValidDuration(0.0F));
  EXPECT_FALSE(isValidDuration(-1.0F));
  EXPECT_FALSE(isValidDuration(std::numeric_limits<float>::infinity()));
  EXPECT_FALSE(isValidDuration(std::nanf("")));
  EXPECT_TRUE(isValidDuration(0.001F));
}

TEST(AudioDecodingTest, ReturnsDurationForLocalWavFile) {
  const std::string input = writeDurationWavFile("audio-duration.wav");

  expectDurationNear(probeDurationWithFilePath(input));

  removeFile(input);
}

TEST(AudioDecodingTest, RejectsUnavailableDurationMetadataFromFilePath) {
  auto result = probeDurationWithFilePath("");

  EXPECT_TRUE(result.is_err());
}

TEST(AudioDecodingTest, ReturnsDurationForMemoryWav) {
  const std::string input = writeDurationWavFile("audio-duration-memory.wav");
  const auto bytes = readFileBytes(input);

  expectDurationNear(probeDurationWithMemory(bytes.data(), bytes.size(), 0));

  removeFile(input);
}

TEST(AudioDecodingTest, RejectsUnavailableDurationMetadataFromMemory) {
  const std::vector<uint8_t> empty;
  auto result = probeDurationWithMemory(empty.data(), empty.size(), 0);

  EXPECT_TRUE(result.is_err());
}

TEST(AudioDecodingTest, RejectsInvalidDurationMetadataFromMemory) {
  const std::vector<uint8_t> invalid = {0x00, 0x01, 0x02};
  auto result = probeDurationWithMemory(invalid.data(), invalid.size(), 0);

  EXPECT_TRUE(result.is_err());
}

TEST(AudioDecodingTest, DecodesLocalWavFile) {
  const std::string input = writeDurationWavFile("audio-decode.wav");

  auto result = decodeWithFilePath(input, static_cast<float>(sampleRate));
  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  EXPECT_EQ(result.unwrap()->getSize(), sampleRate / 2);

  removeFile(input);
}

// Paths arrive already decoded from the JSI layer, so a literal "%20" names the file as written.
TEST(AudioDecodingTest, DecodesFileWhoseNameContainsAPercentEscape) {
  const std::string input = writeDurationWavFile("audio%20decode.wav");

  auto result = decodeWithFilePath(input, static_cast<float>(sampleRate));
  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  EXPECT_EQ(result.unwrap()->getSize(), sampleRate / 2);
  expectDurationNear(probeDurationWithFilePath(input));

  removeFile(input);
}

TEST(AudioDecodingTest, DecodesMemoryWav) {
  const std::string input = writeDurationWavFile("audio-decode-memory.wav");
  const auto bytes = readFileBytes(input);

  auto result = decodeWithMemoryBlock(bytes.data(), bytes.size(), static_cast<float>(sampleRate));
  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  EXPECT_EQ(result.unwrap()->getSize(), sampleRate / 2);

  removeFile(input);
}

TEST(AudioDecodingTest, RejectsUrlProbeWhenFFmpegIsUnavailable) {
  auto result = probeDurationWithUrl("https://example.com/audio.mp3", 0, {});

  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), "Failed to open URL with FFmpeg decoder");
}

TEST(AudioDecodingTest, RejectsEmptyUrlProbe) {
  auto result = probeDurationWithUrl("", 0, {});

  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), "Failed to open URL with FFmpeg decoder: url is empty");
}

// NOLINTEND

} // namespace audioapi::decoding
