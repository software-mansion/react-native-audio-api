#pragma once

#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>
#include <audioapi/libs/miniaudio/miniaudio.h>
#include <audioapi/utils/Macros.h>

#include <cstddef>
#include <functional>
#include <memory>

namespace audioapi::decoding::miniaudio {

/**
 * MiniAudio-backed incremental decoder (Vorbis/Ogg via libvorbis custom backend).
 * Local file / memory only — remote URLs use FfmpegDecoder.
 */
class MiniAudioDecoder : public AudioDecoderBackend {
 public:
  MiniAudioDecoder() = default;
  ~MiniAudioDecoder() override;
  DELETE_COPY_AND_MOVE(MiniAudioDecoder);

  [[nodiscard]] DecoderResult open(const LocalFileSource &source);
  [[nodiscard]] DecoderResult open(const EncodedMemorySource &source);

  [[nodiscard]] size_t readPcmFrames(float *outInterleaved, size_t frameCount) override;
  void close() override;
  [[nodiscard]] bool isOpen() const override;
  [[nodiscard]] DecoderResult seekToTime(double seconds) override;

 private:
  using InitFunction = std::function<ma_result(const ma_decoder_config &, ma_decoder *)>;

  /// Opens decoder_ through @p init, then again with the file's own speakers in WAVE order when
  /// miniaudio's default layout for the channel count names other speakers.
  [[nodiscard]] DecoderResult openDecoder(const InitFunction &init, int sampleRate);
  void teardownDecoder();
  /// Drops a decoder whose ma_decoder_init_* failed. Init has already released what it
  /// acquired, so uninit would close that file a second time.
  void discardFailedDecoder();

  std::unique_ptr<ma_decoder> decoder_;
  EncodedBytes memoryCopy_;
};

} // namespace audioapi::decoding::miniaudio
