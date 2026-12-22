#include <audioapi/utils/files/Path.h>
#include <gtest/gtest.h>
#include <clocale>
#include <string>

namespace audioapi {

TEST(PathTest, NormalizesFileUrls) {
  EXPECT_EQ(path::fromFileUrl("file:///tmp/audio%20segment.m4a"), "/tmp/audio segment.m4a");
}

TEST(PathTest, KeepsFilesystemPaths) {
  EXPECT_EQ(path::fromFileUrl("/tmp/audio%20segment.m4a"), "/tmp/audio%20segment.m4a");
  EXPECT_EQ(path::fromFileUrl("/tmp/audio segment.m4a"), "/tmp/audio segment.m4a");
}

TEST(PathTest, FileUrlsRoundTripToTheSamePath) {
  EXPECT_EQ(path::toFileUrl("/tmp/take%20one.wav"), "file:///tmp/take%2520one.wav");
  EXPECT_EQ(path::toFileUrl("/tmp/take one.wav"), "file:///tmp/take%20one.wav");
  for (const std::string original :
       {"/tmp/take%20one.wav", "/tmp/take one.wav", "/tmp/AudioAPI/rec_1.m4a"}) {
    EXPECT_EQ(path::fromFileUrl(path::toFileUrl(original)), original);
  }
}

TEST(PathTest, KeepsOrdinaryPathsReadableInFileUrls) {
  EXPECT_EQ(path::toFileUrl("/tmp/AudioAPI/rec_1.m4a"), "file:///tmp/AudioAPI/rec_1.m4a");
}

TEST(PathTest, PercentEncodesEveryUtf8ByteInFileUrls) {
  EXPECT_EQ(path::toFileUrl("/tmp/żółw.m4a"), "file:///tmp/%C5%BC%C3%B3%C5%82w.m4a");
  EXPECT_EQ(path::toFileUrl("/tmp/録音.wav"), "file:///tmp/%E9%8C%B2%E9%9F%B3.wav");
  EXPECT_EQ(path::toFileUrl("/tmp/🎵.mp3"), "file:///tmp/%F0%9F%8E%B5.mp3");
}

TEST(PathTest, EscapesNonAsciiBytesWhateverTheLocale) {
  const std::string previousLocale = std::setlocale(LC_CTYPE, nullptr);
  if (std::setlocale(LC_CTYPE, "en_US.ISO8859-1") == nullptr) {
    GTEST_SKIP() << "Latin-1 locale is not installed";
  }

  const auto url = path::toFileUrl("/tmp/żółw.m4a");
  std::setlocale(LC_CTYPE, previousLocale.c_str());
  EXPECT_EQ(url, "file:///tmp/%C5%BC%C3%B3%C5%82w.m4a");
}

TEST(PathTest, DecodesUtf8EscapesInEitherHexCase) {
  EXPECT_EQ(path::fromFileUrl("file:///tmp/%C5%BC%C3%B3%C5%82w.m4a"), "/tmp/żółw.m4a");
  EXPECT_EQ(path::fromFileUrl("file:///tmp/%c5%bc%c3%b3%c5%82w.m4a"), "/tmp/żółw.m4a");
}

TEST(PathTest, KeepsUnescapedUtf8InFileUrls) {
  EXPECT_EQ(path::fromFileUrl("file:///tmp/録音 🎵.wav"), "/tmp/録音 🎵.wav");
}

TEST(PathTest, Utf8FileUrlsRoundTripToTheSamePath) {
  for (const std::string original :
       {"/tmp/żółw.m4a", "/tmp/録音/テイク 1.wav", "/tmp/🎵%20mix.mp3"}) {
    EXPECT_EQ(path::fromFileUrl(path::toFileUrl(original)), original);
  }
}

TEST(PathTest, ReadsTheExtensionOfUtf8FileNames) {
  EXPECT_EQ(path::lowercaseExtension("/tmp/Żółw.WAV"), "wav");
  EXPECT_TRUE(path::hasExtension("/tmp/録音.M4A", {"m4a"}));
}

TEST(PathTest, KeepsMalformedPercentEscapes) {
  EXPECT_EQ(path::percentDecode("/tmp/100%.wav"), "/tmp/100%.wav");
  EXPECT_EQ(path::percentDecode("/tmp/%zz.wav"), "/tmp/%zz.wav");
}

TEST(PathTest, LowercasesTheExtension) {
  EXPECT_EQ(path::lowercaseExtension("/tmp/Take.WAV"), "wav");
}

TEST(PathTest, ReadsTheExtensionFromTheFileNameOnly) {
  EXPECT_EQ(path::lowercaseExtension("/tmp/session.v2/take"), "");
  EXPECT_EQ(path::lowercaseExtension("/tmp/take"), "");
}

TEST(PathTest, MatchesAnyListedExtension) {
  EXPECT_TRUE(path::hasExtension("/tmp/take.MP4", {"m4a", "mp4"}));
  EXPECT_FALSE(path::hasExtension("/tmp/take.flac", {"m4a", "mp4"}));
}

TEST(PathTest, DetectsNonFileProtocols) {
  EXPECT_TRUE(path::hasNonFileProtocol("https://example.com/take.wav"));
  EXPECT_TRUE(path::hasNonFileProtocol("content://media/take"));
  EXPECT_FALSE(path::hasNonFileProtocol("/tmp/take.wav"));
  EXPECT_FALSE(path::hasNonFileProtocol("/tmp/a:b.wav"));
}

} // namespace audioapi
