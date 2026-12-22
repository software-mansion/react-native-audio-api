#include <audioapi/encoding/AudioFileProperties.h>
#include <gtest/gtest.h>

#include <string>
#include <tuple>

namespace audioapi::encoding {

// NOLINTBEGIN

namespace {

AudioFileProperties validProperties() {
  return AudioFileProperties(
      AudioFileProperties::PathConfig{
          .directory = AudioFileProperties::FileDirectory::Cache,
          .subDirectory = "AudioAPI",
          .fileName = "session",
      },
      AudioLayout{.sampleRate = 48000.0F, .channelCount = 2},
      AudioFileProperties::EncodingConfig{
          .format = AudioFileProperties::FileFormat::FLAC,
          .bitRate = 0,
          .bitDepth = AudioFileProperties::BitDepth::Bit16,
          .flacCompressionLevel = 5,
          .iosAudioQuality = AudioFileProperties::IOSAudioQuality::High,
      },
      AudioFileProperties::WriterConfig{.rotateIntervalBytes = 0, .androidFlushIntervalMs = 0});
}

} // namespace

TEST(AudioFilePropertiesTest, AcceptsUsableProperties) {
  EXPECT_TRUE(validProperties().validate().is_ok());
}

TEST(AudioFilePropertiesTest, RejectsAnUnusableFileName) {
  auto properties = validProperties();
  properties.path.fileName = "../escape";
  EXPECT_TRUE(properties.validate().is_err());
}

TEST(AudioFilePropertiesTest, RejectsANonPositiveSampleRate) {
  auto properties = validProperties();
  properties.fileLayout.sampleRate = 0.0F;
  EXPECT_TRUE(properties.validate().is_err());
}

TEST(AudioFilePropertiesTest, RejectsASampleRateAboveTheEncoderLimit) {
  auto properties = validProperties();
  properties.fileLayout.sampleRate = AudioFileProperties::MAX_FILE_SAMPLE_RATE;
  EXPECT_TRUE(properties.validate().is_ok());

  properties.fileLayout.sampleRate = 96000.0F;
  EXPECT_TRUE(properties.validate().is_err());
}

constexpr int FILE_FORMAT_COUNT = static_cast<int>(AudioFileProperties::FileFormat::ALAW) + 1;

/// (format as its enum value, channel count)
class FileChannelCountTest : public ::testing::TestWithParam<std::tuple<int, int>> {};

/// Uncompressed formats hold 1 to 32 channels, ADTS 1 to 6, whose header stops there, and every
/// other codec 1 to 8.
int expectedMaxChannelCount(AudioFileProperties::FileFormat format) {
  using FileFormat = AudioFileProperties::FileFormat;
  switch (format) {
    case FileFormat::WAV:
    case FileFormat::CAF:
    case FileFormat::AIFF:
    case FileFormat::ULAW:
    case FileFormat::ALAW:
      return 32;
    case FileFormat::ADTS:
      return 6;
    default:
      return 8;
  }
}

TEST_P(FileChannelCountTest, AcceptsExactlyTheChannelCountsTheFormatHolds) {
  const auto format = static_cast<AudioFileProperties::FileFormat>(std::get<0>(GetParam()));
  const int channelCount = std::get<1>(GetParam());
  const int maxChannelCount = expectedMaxChannelCount(format);
  auto properties = validProperties();
  properties.encoding.format = format;
  properties.fileLayout.channelCount = channelCount;

  EXPECT_EQ(AudioFileProperties::maxChannelCount(format), maxChannelCount);
  EXPECT_EQ(properties.validate().is_ok(), channelCount >= 1 && channelCount <= maxChannelCount);
}

INSTANTIATE_TEST_SUITE_P(
    EveryFormat,
    FileChannelCountTest,
    ::testing::Combine(::testing::Range(0, FILE_FORMAT_COUNT), ::testing::Range(0, 34)));

TEST(AudioFilePropertiesTest, RejectsAnEnumHoldingNoneOfItsValues) {
  auto properties = validProperties();
  properties.encoding.format = static_cast<AudioFileProperties::FileFormat>(200);
  EXPECT_TRUE(properties.validate().is_err());
}

TEST(AudioFilePropertiesTest, RejectsAFlacLevelOutsideZeroToEight) {
  auto properties = validProperties();
  properties.encoding.flacCompressionLevel = 9;
  EXPECT_TRUE(properties.validate().is_err());

  properties.encoding.flacCompressionLevel = 8;
  EXPECT_TRUE(properties.validate().is_ok());
}

// NOLINTEND

} // namespace audioapi::encoding
