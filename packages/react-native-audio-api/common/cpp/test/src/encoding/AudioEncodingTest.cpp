#include <audioapi/encoding/AudioEncoding.h>
#include <audioapi/encoding/EncoderCapabilities.h>
#include <audioapi/encoding/PlatformFileBackend.h>
#include <audioapi/utils/files/Path.h>
#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace audioapi;

// NOLINTBEGIN

namespace {

constexpr float sampleRate = 48000.0F;

/// Every input format an encoder was switched to, in order.
std::vector<StreamFormat> inputSwitches;
/// The file layout the last encoder was created with.
AudioLayout createdFileLayout;
/// What every fake encoder reports on close.
constexpr double closedSizeMB = 1.5;
constexpr double closedDurationSeconds = 2.5;

/// Writes the mono samples it was given as raw floats, so a test can read back what was encoded.
class RawFloatEncoder final : public AudioEncoder {
 public:
  RawFloatEncoder(const EncoderSettings &settings, bool refusesFrames)
      : AudioEncoder(settings), refusesFrames_(refusesFrames) {}

  OpenEncoderResult open(const StreamFormat &, const EncoderOutputSpec &, const std::string &path)
      override {
    filePath_ = path;
    std::ofstream created(path, std::ios::binary);
    markOpen();
    return OpenEncoderResult::Ok(path);
  }

  EncodeResult encode(const AudioBuffer &input, int numFrames) override {
    if (refusesFrames_) {
      return EncodeResult::Err("encoder refused the frames");
    }
    const float *mono = input.getChannel(0)->begin();
    frames_.insert(frames_.end(), mono, mono + numFrames);
    return EncodeResult::Ok(static_cast<size_t>(numFrames));
  }

  CloseEncoderResult close() override {
    std::ofstream output(filePath_, std::ios::binary);
    output.write(
        reinterpret_cast<const char *>(frames_.data()),
        static_cast<std::streamsize>(frames_.size() * sizeof(float)));
    markClosed();
    return CloseEncoderResult::Ok({closedSizeMB, closedDurationSeconds});
  }

  [[nodiscard]] size_t getFileSizeBytes() const override {
    return frames_.size() * sizeof(float);
  }

 protected:
  OpenEncoderResult reprepareInput(const StreamFormat &inputFormat) override {
    inputSwitches.push_back(inputFormat);
    return OpenEncoderResult::Ok(filePath_);
  }

 private:
  bool refusesFrames_;
  std::vector<float> frames_;
};

PlatformFileBackend makeBackend(bool refusesFrames = false) {
  return PlatformFileBackend{
      // The desktop build supports no format, so the spec is resolved without that check.
      .resolveOutputSpec =
          [](AudioFileProperties::FileFormat format) {
            return Result<EncoderOutputSpec, std::string>::Ok(
                encoder_capabilities::specForFormat(format));
          },
      .resolvePath =
          [](const std::shared_ptr<AudioFileProperties> &, const std::string &fileName) {
            return Result<std::string, std::string>::Ok(::testing::TempDir() + fileName);
          },
      .createEncoder =
          [refusesFrames](const EncoderSettings &settings) {
            createdFileLayout = settings.fileLayout;
            return CreateEncoderResult::Ok(
                std::make_unique<RawFloatEncoder>(settings, refusesFrames));
          },
  };
}

std::shared_ptr<AudioFileProperties> makeProperties(
    const std::string &fileName,
    AudioLayout fileLayout = {.sampleRate = sampleRate, .channelCount = 1}) {
  return std::make_shared<AudioFileProperties>(
      AudioFileProperties::PathConfig{
          .directory = AudioFileProperties::FileDirectory::Cache,
          .subDirectory = "",
          .fileName = fileName,
      },
      fileLayout,
      AudioFileProperties::EncodingConfig{
          .format = AudioFileProperties::FileFormat::WAV,
          .bitRate = 0,
          .bitDepth = AudioFileProperties::BitDepth::Bit16,
          .flacCompressionLevel = 0,
          .iosAudioQuality = AudioFileProperties::IOSAudioQuality::Max,
      },
      AudioFileProperties::WriterConfig{.rotateIntervalBytes = 0, .androidFlushIntervalMs = 0});
}

/// Every channel holds firstSample, firstSample + 1, ...
std::shared_ptr<const AudioBuffer>
makeBuffer(size_t frames, float firstSample, float rate = sampleRate, int channels = 1) {
  auto buffer = std::make_shared<AudioBuffer>(frames, channels, rate);
  for (int channel = 0; channel < channels; ++channel) {
    for (size_t i = 0; i < frames; ++i) {
      (*buffer->getChannel(channel))[i] = firstSample + static_cast<float>(i);
    }
  }
  return buffer;
}

std::string writtenPath(const EncodedFileInfo &info) {
  return path::fromFileUrl(info.path);
}

std::vector<float> readFloats(const std::string &path) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  std::vector<float> frames(static_cast<size_t>(input.tellg()) / sizeof(float));
  input.seekg(0);
  input.read(reinterpret_cast<char *>(frames.data()), frames.size() * sizeof(float));
  return frames;
}

} // namespace

TEST(AudioEncodingTest, EncodesBuffersBackToBackAcrossChunks) {
  const auto backend = makeBackend();
  // Longer than one 4096-frame chunk, so chunking offsets are exercised.
  const auto first = makeBuffer(5000, 0.0F);
  const auto second = makeBuffer(3, 5000.0F);

  auto result = audioencoding::encodeAudioData(
      {first, second}, makeProperties("encode-back-to-back"), backend);

  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  EXPECT_EQ(result.unwrap().size, closedSizeMB);
  EXPECT_EQ(result.unwrap().duration, closedDurationSeconds);
  const auto frames = readFloats(writtenPath(result.unwrap()));
  ASSERT_EQ(frames.size(), 5003U);
  for (size_t i = 0; i < frames.size(); ++i) {
    ASSERT_EQ(frames[i], static_cast<float>(i)) << "at frame " << i;
  }
  std::filesystem::remove(writtenPath(result.unwrap()));
}

TEST(AudioEncodingTest, SwitchesTheEncoderInputWhenTheBufferLayoutChanges) {
  const auto backend = makeBackend();
  inputSwitches.clear();

  auto result = audioencoding::encodeAudioData(
      {makeBuffer(4, 0.0F),
       makeBuffer(3, 4.0F, 44100.0F, 2),
       makeBuffer(2, 7.0F, 44100.0F, 2),
       makeBuffer(1, 9.0F)},
      makeProperties("encode-mixed-layouts"),
      backend);

  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  // Only a layout change switches the input: the second stereo buffer reuses the first's.
  ASSERT_EQ(inputSwitches.size(), 2U);
  EXPECT_EQ(inputSwitches[0].layout, (AudioLayout{.sampleRate = 44100.0F, .channelCount = 2}));
  EXPECT_EQ(inputSwitches[1].layout, (AudioLayout{.sampleRate = sampleRate, .channelCount = 1}));
  EXPECT_EQ(
      readFloats(writtenPath(result.unwrap())),
      (std::vector<float>{0.0F, 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F, 7.0F, 8.0F, 9.0F}));
  std::filesystem::remove(writtenPath(result.unwrap()));
}

TEST(AudioEncodingTest, CapsAnUnsetFileLayoutAtWhatAFileHolds) {
  const auto backend = makeBackend();

  auto result = audioencoding::encodeAudioData(
      {makeBuffer(4, 0.0F, 96000.0F, 6)},
      makeProperties("encode-unset-layout", {.sampleRate = 0, .channelCount = 0}),
      backend);

  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  EXPECT_EQ(createdFileLayout, (AudioLayout{.sampleRate = 48000.0F, .channelCount = 6}));
  std::filesystem::remove(writtenPath(result.unwrap()));
}

TEST(AudioEncodingTest, CapsAnUnsetChannelCountAtTheFormatsMaximum) {
  const auto backend = makeBackend();
  auto properties = makeProperties("encode-unset-adts", {.sampleRate = 0, .channelCount = 0});
  properties->encoding.format = AudioFileProperties::FileFormat::ADTS;

  auto result =
      audioencoding::encodeAudioData({makeBuffer(4, 0.0F, sampleRate, 8)}, properties, backend);

  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  EXPECT_EQ(createdFileLayout.channelCount, 6);
  std::filesystem::remove(writtenPath(result.unwrap()));
}

TEST(AudioEncodingTest, KeepsEveryChannelOfAnUncompressedFile) {
  const auto backend = makeBackend();
  auto properties = makeProperties("encode-unset-wide", {.sampleRate = 0, .channelCount = 0});

  auto result =
      audioencoding::encodeAudioData({makeBuffer(4, 0.0F, sampleRate, 32)}, properties, backend);

  ASSERT_TRUE(result.is_ok()) << result.unwrap_err();
  EXPECT_EQ(createdFileLayout.channelCount, 32);
  std::filesystem::remove(writtenPath(result.unwrap()));
}

TEST(AudioEncodingTest, RejectsMoreChannelsThanTheFormatHolds) {
  const auto backend = makeBackend();
  auto properties =
      makeProperties("encode-too-wide", {.sampleRate = sampleRate, .channelCount = 33});

  auto result = audioencoding::encodeAudioData({makeBuffer(4, 0.0F)}, properties, backend);

  ASSERT_TRUE(result.is_err());
  EXPECT_FALSE(std::filesystem::exists(::testing::TempDir() + "encode-too-wide.wav"));
}

TEST(AudioEncodingTest, RejectsEmptyInput) {
  const auto backend = makeBackend();
  auto result = audioencoding::encodeAudioData({}, makeProperties("encode-empty"), backend);
  EXPECT_TRUE(result.is_err());
}

TEST(AudioEncodingTest, LeavesNoFileWhenEncodingFails) {
  const auto backend = makeBackend(/*refusesFrames=*/true);

  auto result = audioencoding::encodeAudioData(
      {makeBuffer(4, 0.0F)}, makeProperties("encode-failing"), backend);

  ASSERT_TRUE(result.is_err());
  EXPECT_FALSE(std::filesystem::exists(::testing::TempDir() + "encode-failing.wav"));
}

/// Lets a test hold the first open inside open(), before its file exists, while a second open
/// competes for a name. Every wait is bounded, so a broken handshake fails instead of hanging.
struct OpenHandshake {
  static constexpr auto timeout = std::chrono::seconds(5);
  /// How long a second open gets to reach open() while the first one is held. Only a regression
  /// (name selection no longer serialized) lets it get there.
  static constexpr auto overlapWindow = std::chrono::milliseconds(200);

  std::mutex mutex;
  std::condition_variable changed;
  int createdEncoders = 0;
  int openingEncoders = 0;
  bool firstReleased = false;
  bool openedConcurrently = false;

  template <typename Predicate>
  bool waitFor(std::chrono::milliseconds limit, Predicate predicate) {
    std::unique_lock lock(mutex);
    return changed.wait_for(lock, limit, predicate);
  }

  void update(const std::function<void()> &change) {
    {
      std::scoped_lock lock(mutex);
      change();
    }
    changed.notify_all();
  }
};

/// The first encoder holds its open() until the test releases it.
class HeldOpeningEncoder final : public AudioEncoder {
 public:
  HeldOpeningEncoder(const EncoderSettings &settings, OpenHandshake &handshake, bool isFirst)
      : AudioEncoder(settings), handshake_(handshake), isFirst_(isFirst) {}

  OpenEncoderResult open(const StreamFormat &, const EncoderOutputSpec &, const std::string &path)
      override {
    handshake_.update([this] {
      handshake_.openedConcurrently |= handshake_.openingEncoders > 0;
      ++handshake_.openingEncoders;
    });
    if (isFirst_) {
      handshake_.waitFor(OpenHandshake::timeout, [this] { return handshake_.firstReleased; });
    }
    filePath_ = path;
    std::ofstream created(path, std::ios::binary);
    markOpen();
    handshake_.update([this] { --handshake_.openingEncoders; });
    return OpenEncoderResult::Ok(path);
  }

  EncodeResult encode(const AudioBuffer &, int numFrames) override {
    return EncodeResult::Ok(static_cast<size_t>(numFrames));
  }

  CloseEncoderResult close() override {
    markClosed();
    return CloseEncoderResult::Ok({0.0, 0.0});
  }

  [[nodiscard]] size_t getFileSizeBytes() const override {
    return 0;
  }

 protected:
  OpenEncoderResult reprepareInput(const StreamFormat &) override {
    return OpenEncoderResult::Ok(filePath_);
  }

 private:
  OpenHandshake &handshake_;
  bool isFirst_;
};

TEST(AudioEncodingTest, ConcurrentOpensNeverShareAGeneratedName) {
  const std::string directory = ::testing::TempDir() + "concurrent-opens/";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);
  OpenHandshake handshake;
  const PlatformFileBackend backend{
      .resolveOutputSpec =
          [](AudioFileProperties::FileFormat format) {
            return Result<EncoderOutputSpec, std::string>::Ok(
                encoder_capabilities::specForFormat(format));
          },
      .resolvePath =
          [&directory](const std::shared_ptr<AudioFileProperties> &, const std::string &fileName) {
            return Result<std::string, std::string>::Ok(directory + fileName);
          },
      // Runs before name selection, so a created encoder marks an open that reached it.
      .createEncoder =
          [&handshake](const EncoderSettings &settings) {
            bool isFirst = false;
            handshake.update([&] { isFirst = handshake.createdEncoders++ == 0; });
            return CreateEncoderResult::Ok(
                std::make_unique<HeldOpeningEncoder>(settings, handshake, isFirst));
          },
  };
  const auto properties = makeProperties("");
  const StreamFormat inputFormat{.layout = {.sampleRate = sampleRate, .channelCount = 1}};
  const auto openEncoded = [&] {
    return openFileEncoder(backend, properties, "encoded", inputFormat);
  };

  std::string firstPath;
  std::thread first([&] {
    auto result = openEncoded();
    ASSERT_TRUE(result.is_ok());
    firstPath = result.unwrap()->getFilePath();
  });
  const bool firstIsHeld =
      handshake.waitFor(OpenHandshake::timeout, [&] { return handshake.openingEncoders == 1; });

  std::string secondPath;
  std::thread second([&] {
    auto result = openEncoded();
    ASSERT_TRUE(result.is_ok());
    secondPath = result.unwrap()->getFilePath();
  });
  const bool secondCompetes =
      handshake.waitFor(OpenHandshake::timeout, [&] { return handshake.createdEncoders == 2; });
  handshake.waitFor(OpenHandshake::overlapWindow, [&] { return handshake.openingEncoders == 2; });

  handshake.update([&] { handshake.firstReleased = true; });
  first.join();
  second.join();

  ASSERT_TRUE(firstIsHeld);
  ASSERT_TRUE(secondCompetes);
  EXPECT_FALSE(handshake.openedConcurrently);
  EXPECT_NE(secondPath, firstPath);
  std::filesystem::remove_all(directory);
}

// NOLINTEND
