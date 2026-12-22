#include <audioapi/encoding/AudioFileProperties.h>
#include <audioapi/encoding/EncoderFactory.h>
#include <audioapi/encoding/PlatformEncoder.h>

#if !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED
#include <audioapi/encoding/backends/OggOpusEncoder.h>
#endif

#include <memory>
#include <utility>

namespace audioapi::encoding {

CreateEncoderResult createEncoder(const EncoderSettings &settings) {
#if !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED
  if (settings.encoding.format == AudioFileProperties::FileFormat::OPUS_OGG) {
    return Ok(std::make_unique<ogg_opus::OggOpusEncoder>(settings));
  }
#endif
  auto encoder = createPlatformEncoder(settings);
  if (encoder == nullptr) {
    return Err("Audio file recording requires iOS or Android.");
  }
  return Ok(std::move(encoder));
}

} // namespace audioapi::encoding
