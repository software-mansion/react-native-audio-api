// The engine behind AudioBufferSourceNode.web.ts: the native BufferProcessor, compiled to
// WebAssembly and driven by bufferSourceProcessor.ts. All sources of a context share one instance
// of the module, because browsers reserve gigabytes of address space for each.
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/audiodata/AudioContent.h>
#include <audioapi/core/sources/buffer/BufferProcessor.h>
#include <audioapi/dsp/Wsola.h>
#include <audioapi/utils/Constants.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>

using namespace audioapi;

namespace {

/// Copies @p frames samples to @p destination, see bufferSourceProcessor.ts.
extern "C" __attribute__((import_name("loadSamples"))) void
loadSamples(const void *source, int channel, int offset, int frames, float *destination);

/// @brief The samples of an AudioBuffer, which stay in JavaScript: copying a whole song would hold up
/// the audio thread, and the memory of the module never shrinks.
class RemoteContent final : public AudioContent {
 public:
  RemoteContent(const void *source, int frames, float sampleRate)
      : source_(source), size_(frames), sampleRate_(sampleRate) {}

  [[nodiscard]] size_t getSize() const noexcept override {
    return size_;
  }
  [[nodiscard]] float getSampleRate() const noexcept override {
    return sampleRate_;
  }
  void read(size_t channel, size_t offset, std::span<float> output) const override {
    loadSamples(
        source_,
        static_cast<int>(channel),
        static_cast<int>(offset),
        static_cast<int>(output.size()),
        output.data());
  }

 private:
  const void *source_;
  size_t size_;
  float sampleRate_;
};

struct Source {
  Source(float sampleRate, int channels, int frames, float bufferRate, bool pitchCorrection)
      : pitchCorrection(pitchCorrection),
        output(RENDER_QUANTUM_SIZE, channels, sampleRate),
        processor(sampleRate) {
    if (pitchCorrection) {
      processor.enablePitchCorrection(static_cast<size_t>(channels));
    }
    (void)processor.exchangeContent(std::make_shared<RemoteContent>(this, frames, bufferRate));
  }

  bool pitchCorrection;
  DSPAudioBuffer output;
  BufferProcessor processor;
};

} // namespace

#define EXPORT(name) extern "C" __attribute__((export_name(#name)))

EXPORT(create)
Source *create(float sampleRate, int channels, int frames, float bufferRate, bool pitchCorrection) {
  return new Source(sampleRate, channels, frames, bufferRate, pitchCorrection);
}

EXPORT(destroy) void destroy(Source *source) {
  delete source;
}

EXPORT(outputChannel) float *outputChannel(Source *source, int channel) {
  return source->output.getChannel(channel)->begin();
}

EXPORT(setLoop) void setLoop(Source *source, bool loop, double start, double end) {
  source->processor.setLoop(loop);
  source->processor.setLoopStart(start);
  source->processor.setLoopEnd(end);
}

/// @param offset, duration In seconds of the buffer; a negative duration plays all of it.
EXPORT(start) void start(Source *source, double offset, double duration) {
  source->processor.seek(offset);
  if (duration >= 0) {
    source->processor.setDuration(duration);
  }
}

/// @brief Renders into the start of the output channels.
/// @return Whether this was the end of the source.
EXPORT(render) bool render(Source *source, int frames, float playbackRate, float pitchFactor) {
  const float speed = source->pitchCorrection
      ? std::clamp(playbackRate, 0.0f, dsp::Wsola::MAX_PLAYBACK_RATE)
      : playbackRate * pitchFactor;
  return source->processor.process(
      source->output, 0, static_cast<size_t>(frames), speed, pitchFactor);
}

/// @return The position in the buffer, in seconds.
EXPORT(getTime) double getTime(Source *source) {
  return source->processor.getTime();
}

EXPORT(takeLoops) int takeLoops(Source *source) {
  return source->processor.takeLoops();
}
