#pragma once

#include <audioapi/decoding/backends/AudioDecoderBackend.h>

#include <algorithm>
#include <cstddef>
#include <future>
#include <utility>

// NOLINTBEGIN

namespace audioapi {

/// Delivers @p readableFrames frames, then fails the way a lost connection does: the read comes back
/// empty and the backend closes itself, since it cannot continue.
class FailingDecoder : public decoding::AudioDecoderBackend {
 public:
  FailingDecoder(int sampleRate, size_t readableFrames) : framesLeft_(readableFrames) {
    outputChannels_ = 1;
    outputSampleRate_ = sampleRate;
  }

  size_t readPcmFrames(float *outInterleaved, size_t frameCount) override {
    const size_t frames = std::min(frameCount, framesLeft_);
    std::fill_n(outInterleaved, frames, 0.5F);
    framesLeft_ -= frames;
    if (frames == 0) {
      close();
    }
    return frames;
  }

  decoding::DecoderResult seekToTime(double /*seconds*/) override {
    return Err("connection lost");
  }

  void close() override {
    isOpen_ = false;
  }

  bool isOpen() const override {
    return isOpen_;
  }

 private:
  size_t framesLeft_;
  bool isOpen_ = true;
};

/// Delivers @p readableFrames frames, then blocks like a slow network until @p connection is ready.
class StallingDecoder : public decoding::AudioDecoderBackend {
 public:
  StallingDecoder(int sampleRate, size_t readableFrames, std::shared_future<void> connection)
      : framesBeforeStall_(readableFrames), connection_(std::move(connection)) {
    outputChannels_ = 1;
    outputSampleRate_ = sampleRate;
  }

  size_t readPcmFrames(float *outInterleaved, size_t frameCount) override {
    if (framesBeforeStall_ == 0) {
      connection_.wait();
    }
    framesBeforeStall_ -= std::min(frameCount, framesBeforeStall_);
    std::fill_n(outInterleaved, frameCount, 0.5F);
    return frameCount;
  }

  decoding::DecoderResult seekToTime(double /*seconds*/) override {
    connection_.wait();
    return Ok(None);
  }

  void close() override {
    isOpen_ = false;
  }

  bool isOpen() const override {
    return isOpen_;
  }

 private:
  size_t framesBeforeStall_;
  std::shared_future<void> connection_;
  bool isOpen_ = true;
};

} // namespace audioapi

// NOLINTEND
