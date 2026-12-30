#pragma once

#include <algorithm>
#include <cstddef>
#include <span>

namespace audioapi {

/// @brief What a buffer source plays: the samples of an AudioBuffer, or samples that are somewhere
/// else and only fetched when they are needed.
class AudioContent {
 public:
  AudioContent() = default;
  AudioContent(const AudioContent &) = default;
  AudioContent(AudioContent &&) = default;
  AudioContent &operator=(const AudioContent &) = default;
  AudioContent &operator=(AudioContent &&) = default;
  virtual ~AudioContent() = default;

  /// In frames.
  [[nodiscard]] virtual size_t getSize() const noexcept = 0;
  [[nodiscard]] virtual float getSampleRate() const noexcept = 0;

  /// @brief Fills @p output with the samples of @p channel from the frame @p offset on.
  /// @note The caller stays within getSize().
  virtual void read(size_t channel, size_t offset, std::span<float> output) const = 0;

  /// @brief The same samples as read(), the last one first.
  virtual void readReversed(size_t channel, size_t offset, std::span<float> output) const {
    read(channel, offset, output);
    std::ranges::reverse(output);
  }
};

} // namespace audioapi
