#pragma once

#include <audioapi/core/inputs/AudioFileWriter.h>
#include <audioapi/encoding/AudioEncoder.h>
#include <audioapi/encoding/AudioFileProperties.h>

#include <atomic>
#include <cstddef>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// NOLINTBEGIN

namespace audioapi::test {

/// Shared by every encoder a session opens. Written on the worker thread; read by the test
/// after close(), which joins that worker.
struct FakeEncoderLog {
  std::atomic<size_t> fileSizeBytes{0};
  std::atomic<int> encodedBuffers{0};
  std::atomic<int> closedFiles{0};
  std::atomic<bool> failNextOpen{false};
  std::atomic<bool> failNextReprepare{false};
  std::atomic<bool> failNextClose{false};
  std::atomic<bool> failNextEncode{false};
  /// Fails the next reprepare as one that could not flush the old conversion.
  std::atomic<bool> loseAudioAtNextReprepare{false};
  /// Creates the first resolved path on disk before returning it, so the writer finds it
  /// taken whatever name it generated.
  std::atomic<bool> occupyFirstResolvedPath{false};
  double fileSizeMB = 1.0;
  double fileDurationSec = 2.0;

  std::mutex mutex;
  /// Resolved paths are this prefix plus the bare file name; empty by default so a test can
  /// assert on the names directly.
  std::string pathPrefix;
  std::vector<std::string> openedFileNames;
  StreamFormat lastOpenedFormat{};
  size_t lastOpenedMaxFramesPerBuffer = 0;
  StreamFormat lastRepreparedFormat{};
  size_t lastRepreparedMaxFramesPerBuffer = 0;
  encoding::EncoderOutputSpec outputSpec{
      .container = encoding::AudioContainer::WAV,
      .codec = encoding::AudioCodec::PCM,
      .extension = "wav"};
};

class FakeEncoder final : public encoding::AudioEncoder {
 public:
  FakeEncoder(const encoding::EncoderSettings &settings, FakeEncoderLog &log)
      : encoding::AudioEncoder(settings), log_(log) {}

  encoding::OpenEncoderResult open(
      const StreamFormat &inputFormat,
      const encoding::EncoderOutputSpec & /*outputSpec*/,
      const std::string &filePath) override {
    if (log_.failNextOpen.exchange(false)) {
      return encoding::OpenEncoderResult::Err("encoder refused to open");
    }
    inputFormat_ = inputFormat;
    filePath_ = filePath;
    {
      std::scoped_lock lock(log_.mutex);
      log_.lastOpenedFormat = inputFormat;
      log_.lastOpenedMaxFramesPerBuffer = inputFormat.maxFramesPerBuffer;
    }
    markOpen();
    return encoding::OpenEncoderResult::Ok(filePath);
  }

  /// Mirrors IOSEncoder::reprepareInput.
  encoding::OpenEncoderResult reprepareInput(const StreamFormat &inputFormat) override {
    if (!isOpen()) {
      return encoding::OpenEncoderResult::Err("encoder is not open");
    }
    if (log_.loseAudioAtNextReprepare.exchange(false)) {
      noteFormatChangeLoss("encoder could not flush the old conversion");
      return encoding::OpenEncoderResult::Err("encoder refused the new input format");
    }
    if (log_.failNextReprepare.exchange(false)) {
      return encoding::OpenEncoderResult::Err("encoder refused the new input format");
    }
    inputFormat_ = inputFormat;
    {
      std::scoped_lock lock(log_.mutex);
      log_.lastRepreparedFormat = inputFormat;
      log_.lastRepreparedMaxFramesPerBuffer = inputFormat.maxFramesPerBuffer;
    }
    return encoding::OpenEncoderResult::Ok(filePath_);
  }

  encoding::EncodeResult encode(const AudioBuffer & /*input*/, int numFrames) override {
    if (log_.failNextEncode.exchange(false)) {
      return encoding::EncodeResult::Err("encoder failed to write the buffer");
    }
    addEncodedFrames(static_cast<size_t>(numFrames));
    log_.encodedBuffers.fetch_add(1, std::memory_order_acq_rel);
    return encoding::EncodeResult::Ok(static_cast<size_t>(numFrames));
  }

  encoding::CloseEncoderResult close() override {
    markClosed();
    log_.closedFiles.fetch_add(1, std::memory_order_acq_rel);
    if (log_.failNextClose.exchange(false)) {
      return encoding::CloseEncoderResult::Err("encoder failed to finalize the file");
    }
    return encoding::CloseEncoderResult::Ok({log_.fileSizeMB, log_.fileDurationSec});
  }

  [[nodiscard]] size_t getFileSizeBytes() const override {
    return log_.fileSizeBytes.load(std::memory_order_acquire);
  }

 private:
  FakeEncoderLog &log_;
};

/// Stands in for the platform steps the desktop test build cannot perform. Resolved paths are
/// the bare file names, so a test can assert on them directly.
inline encoding::PlatformFileBackend makeFakeBackend(FakeEncoderLog &log) {
  return encoding::PlatformFileBackend{
      .resolveOutputSpec =
          [&log](encoding::AudioFileProperties::FileFormat /*format*/) {
            std::scoped_lock lock(log.mutex);
            return Result<encoding::EncoderOutputSpec, std::string>::Ok(log.outputSpec);
          },
      .resolvePath =
          [&log](
              const std::shared_ptr<encoding::AudioFileProperties> & /*properties*/,
              const std::string &fileName) {
            std::scoped_lock lock(log.mutex);
            log.openedFileNames.push_back(fileName);
            const std::string path = log.pathPrefix + fileName;
            if (log.occupyFirstResolvedPath.exchange(false)) {
              std::ofstream(path).put('\0');
            }
            return Result<std::string, std::string>::Ok(path);
          },
      .createEncoder =
          [&log](const encoding::EncoderSettings &settings) -> encoding::CreateEncoderResult {
        return encoding::CreateEncoderResult::Ok(std::make_unique<FakeEncoder>(settings, log));
      },
  };
}

/// WAV properties for a recording in the cache directory; the fake backend never writes them.
inline std::shared_ptr<encoding::AudioFileProperties> wavFileProperties(int channelCount = 1) {
  return std::make_shared<encoding::AudioFileProperties>(
      encoding::AudioFileProperties::PathConfig{
          .directory = encoding::AudioFileProperties::FileDirectory::Cache,
          .subDirectory = "",
          .fileName = "",
      },
      AudioLayout{.sampleRate = 48000.0F, .channelCount = channelCount},
      encoding::AudioFileProperties::EncodingConfig{
          .format = encoding::AudioFileProperties::FileFormat::WAV,
          .bitRate = 0,
          .bitDepth = encoding::AudioFileProperties::BitDepth::Bit16,
          .flacCompressionLevel = 0,
          .iosAudioQuality = encoding::AudioFileProperties::IOSAudioQuality::High,
      },
      encoding::AudioFileProperties::WriterConfig{
          .rotateIntervalBytes = 0, .androidFlushIntervalMs = 0});
}

} // namespace audioapi::test

// NOLINTEND
