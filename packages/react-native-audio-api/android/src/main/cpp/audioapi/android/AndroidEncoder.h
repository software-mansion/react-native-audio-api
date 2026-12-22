#pragma once

#include <audioapi/encoding/AudioEncoder.h>
#include <audioapi/utils/Result.hpp>

#include <memory>
#include <string>
#include "audioapi/utils/Macros.h"

namespace audioapi::android::encoding {

class IEncoderBackend;

/// Android system-API encoder (RIFF / MediaCodec + MediaMuxer).
class AndroidEncoder : public audioapi::encoding::AudioEncoder {
 public:
  explicit AndroidEncoder(const audioapi::encoding::EncoderSettings &settings);
  ~AndroidEncoder() override;
  DELETE_COPY_AND_MOVE(AndroidEncoder);

  audioapi::encoding::OpenEncoderResult open(
      const StreamFormat &inputFormat,
      const audioapi::encoding::EncoderOutputSpec &outputSpec,
      const std::string &filePath) override;

  audioapi::encoding::EncodeResult encode(const AudioBuffer &input, int numFrames) override;

  audioapi::encoding::CloseEncoderResult close() override;

  [[nodiscard]] size_t getFileSizeBytes() const override;

 protected:
  /// Only the conversion stage is rebuilt; the backend keeps writing at outputLayout_.
  audioapi::encoding::OpenEncoderResult reprepareInput(const StreamFormat &inputFormat) override;

 private:
  static constexpr int RESAMPLE_MAX_IN_FRAMES = 4096;

  struct ConversionState;

  /// Sets conversion_ to what converts frames from @p inputFormat to the backend's effective
  /// format (outputLayout_), or clears it when the two already match.
  [[nodiscard]] Result<NoneType, std::string> prepareConversion(const StreamFormat &inputFormat);

  /// Input that differs from the backend's effective format: channel mapping and resampling
  /// stay planar, and the backend interleaves while it quantizes.
  [[nodiscard]] Result<NoneType, std::string> encodeConverted(
      const AudioBuffer &input,
      int numFrames);

  /// Encodes the frames the resampler still holds back; a no-op without one.
  [[nodiscard]] Result<NoneType, std::string> drainResampler();

  std::unique_ptr<IEncoderBackend> backend_;

  /// What the backend encodes at; the input differs from it only when conversion_ is set.
  AudioLayout outputLayout_;

  std::unique_ptr<ConversionState> conversion_; // null when no conversion is needed
};

} // namespace audioapi::android::encoding
