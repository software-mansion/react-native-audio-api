#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/encoding/StreamFormat.h>
#include <audioapi/utils/Macros.h>
#include <audioapi/utils/Result.hpp>

#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace audioapi {

/// Receives a stream of audio frames: a file writer, a JS callback, a bridge into a graph.
/// Called on a worker thread, never on the real-time thread and never concurrently, except
/// invalidate(), which comes from the JS thread.
class AudioConsumer {
 public:
  AudioConsumer() = default;
  virtual ~AudioConsumer() = default;
  DELETE_COPY_AND_MOVE(AudioConsumer);

  /// A stream in @p format starts, or the consumer joins a running one.
  virtual Result<NoneType, std::string> prepare(const StreamFormat &format) = 0;

  /// The next @p numFrames frames of the stream; @p frames is valid only for the call. Keep it
  /// short: a slow consume() delays the other consumers.
  virtual Result<NoneType, std::string> consume(const AudioBuffer &frames, size_t numFrames) = 0;

  /// The stream continues in @p format. Closes and prepares again by default.
  virtual Result<NoneType, std::string> reprepare(const StreamFormat &format) {
    if (auto closed = close(); closed.is_err()) {
      return closed;
    }
    return prepare(format);
  }

  /// The stream ended or the consumer was removed; it may be prepared again later. Fails when
  /// what the consumer produced could not be finished.
  virtual Result<NoneType, std::string> close() = 0;

  /// Drops every JS reference it holds. The consumer may still be fed afterwards.
  virtual void invalidate() {}
};

/// A consumer whose stream ends in an @p Output, kept until the typed pointer's holder calls
/// takeOutput(). Subclasses implement finish() and reprepare(): the default close-and-prepare
/// would cut the output short.
template <typename Output>
class ProducingAudioConsumer : public AudioConsumer {
 public:
  /// Keeps finish()'s output, replacing one nobody took; a failed finish() keeps nothing.
  Result<NoneType, std::string> close() final {
    auto finished = finish();
    if (finished.is_err()) {
      return Err(finished.unwrap_err());
    }

    std::scoped_lock lock(outputMutex_);
    output_ = std::move(finished).unwrap();
    return Ok(None);
  }

  Result<NoneType, std::string> reprepare(const StreamFormat &format) override = 0;

  /// Any thread. The last close()'s output, handed out once.
  [[nodiscard]] std::optional<Output> takeOutput() {
    std::scoped_lock lock(outputMutex_);
    return std::exchange(output_, std::nullopt);
  }

 protected:
  /// close(), returning what the stream produced.
  virtual Result<Output, std::string> finish() = 0;

 private:
  std::mutex outputMutex_;
  std::optional<Output> output_;
};

} // namespace audioapi
