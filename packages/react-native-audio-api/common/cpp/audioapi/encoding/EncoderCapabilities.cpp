#include <audioapi/encoding/EncoderCapabilities.h>
#include <audioapi/encoding/PlatformEncoder.h>

#include <algorithm>
#include <cstddef>
#include <string>

namespace audioapi::encoding {

using FileFormat = AudioFileProperties::FileFormat;

EncoderOutputSpec specForFormat(FileFormat format) {
  const auto index = static_cast<size_t>(format);
  return index < kSpecsByFormat.size() ? kSpecsByFormat[index]
                                       : kSpecsByFormat[static_cast<size_t>(FileFormat::WAV)];
}

bool isSupported(AudioContainer container, AudioCodec codec) {
  const auto matches = [container, codec](FileFormat format) {
    const EncoderOutputSpec spec = specForFormat(format);
    return spec.container == container && spec.codec == codec;
  };
#if !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED
  if (matches(FileFormat::OPUS_OGG)) {
    return true;
  }
#endif
  return std::ranges::any_of(platformEncoderFormats(), matches);
}

Result<EncoderOutputSpec, std::string> resolveOutputSpec(FileFormat format) {
  EncoderOutputSpec spec = specForFormat(format);
  if (isSupported(spec.container, spec.codec)) {
    return Ok(spec);
  }

  std::string message = std::string(toString(spec.codec)) + " in " + toString(spec.container) +
      " cannot be encoded on this platform. Choose a format listed as supported for it.";
  return Err(message);
}

} // namespace audioapi::encoding
