#pragma once

#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>
#include <audioapi/utils/Macros.h>

#include <memory>

namespace audioapi::decoding {

/**
 * A platform's system decoder (iOS / Android): the sources each of them opens, and their
 * shared open state.
 *
 * Metadata lives on `AudioDecoderBackend`; subclasses release platform
 * resources in `releaseImpl()` (e.g. `impl_.reset()`).
 */
class PlatformDecoder : public AudioDecoderBackend {
 public:
  PlatformDecoder() = default;
  ~PlatformDecoder() override = default;
  DELETE_COPY_AND_MOVE(PlatformDecoder);

  [[nodiscard]] virtual DecoderResult open(const LocalFileSource &source) = 0;
  [[nodiscard]] virtual DecoderResult open(const EncodedMemorySource &source) = 0;

  void close() final {
    releaseImpl();
    resetOpenMetadata();
    open_ = false;
  }

  [[nodiscard]] bool isOpen() const final {
    return open_;
  }

 protected:
  /// Drop platform-native decoder resources (ExtAudioFile / MediaCodec, etc.).
  virtual void releaseImpl() = 0;

  bool open_ = false;
};

/// The platform's system decoder, not open yet, or nullptr where there is none.
/// @note Defined by each platform, like `createPlatformAudioPlayer()`.
[[nodiscard]] std::unique_ptr<PlatformDecoder> createPlatformDecoder();

/// Whether the system decoder is tried before the bundled miniaudio one; the other is the fallback.
/// @note Defined by each platform, like `createPlatformAudioPlayer()`.
[[nodiscard]] bool prefersPlatformDecoder();

} // namespace audioapi::decoding
