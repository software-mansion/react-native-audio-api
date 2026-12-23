#pragma once

#include <audioapi/encoding/AudioEncoder.h>
#include <audioapi/utils/Result.hpp>

#include <memory>
#include <string>

namespace audioapi::ios::encoding {

struct IOSEncoderState;

/// iOS system-API encoder backed by AVAudioFile + AVAudioConverter.
class IOSEncoder : public audioapi::encoding::AudioEncoder {
 public:
  explicit IOSEncoder(const audioapi::encoding::EncoderSettings &settings);
  ~IOSEncoder() override;

  audioapi::encoding::OpenEncoderResult open(
      const StreamFormat &inputFormat,
      const audioapi::encoding::EncoderOutputSpec &outputSpec,
      const std::string &filePath) override;

  audioapi::encoding::EncodeResult encode(const AudioBuffer &input, int numFrames) override;

  audioapi::encoding::CloseEncoderResult close() override;

  [[nodiscard]] size_t getFileSizeBytes() const override;

 protected:
  /// Only the converter, which is built for the input, is rebuilt; the output file stays open.
  audioapi::encoding::OpenEncoderResult reprepareInput(const StreamFormat &inputFormat) override;

 private:
  /// Builds the input format, converter and conversion buffers for an already open file.
  Result<NoneType, std::string> prepareConversionPipeline(const StreamFormat &inputFormat);
  void releaseConversionPipeline();
  /// Writes the frames the converter still holds back; the converter takes no input after it.
  Result<NoneType, std::string> drainConverter();

  std::unique_ptr<IOSEncoderState> state_;
};

} // namespace audioapi::ios::encoding
