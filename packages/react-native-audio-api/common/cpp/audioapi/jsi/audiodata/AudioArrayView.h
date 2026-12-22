#pragma once

#include <audioapi/audiodata/AudioArray.hpp>

#include <jsi/jsi.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace audioapi {

/// Exposes an `AudioArray`'s samples to JS without copying: `jsi::ArrayBuffer(runtime, view)`.
/// The view shares ownership of the array, so the samples live as long as the JS `ArrayBuffer`.
class AudioArrayView : public facebook::jsi::MutableBuffer {
 public:
  explicit AudioArrayView(std::shared_ptr<AudioArray> array) : array_(std::move(array)) {}

  [[nodiscard]] size_t size() const override {
    return array_->getSize() * sizeof(float);
  }

  uint8_t *data() override {
    return reinterpret_cast<uint8_t *>(array_->begin());
  }

 private:
  std::shared_ptr<AudioArray> array_;
};

} // namespace audioapi
