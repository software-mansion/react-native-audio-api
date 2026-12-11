#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/BufferProcessingDirection.h>
#include <audioapi/core/sources/buffer/BufferProcessorBase.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/utils/Macros.h>
#include <algorithm>
#include <cstddef>
#include <memory>

namespace audioapi {

void BufferProcessorBase::process(
    DSPAudioBuffer &output,
    size_t writeIndex,
    size_t framesLeft,
    double rate,
    bool interpolate,
    float outputSampleRate) {
  setProcessingDirection(rate);

  while (framesLeft > 0) {
    // Several short buffers can be crossed at once: consume until the cursor is inside one.
    while (atBoundary()) {
      const double positionBefore = position_;
      const AudioBuffer *bufferBefore = getBuffer().get();
      if (!shouldProcessFurther()) {
        output.zero(writeIndex, framesLeft);
        return;
      }
      // A degenerate loop range (e.g. loopStart past the buffer end) cannot move the cursor
      // back inside; bail out instead of spinning on the audio thread.
      if (atBoundary() && position_ == positionBefore && getBuffer().get() == bufferBefore) {
        output.zero(writeIndex, framesLeft);
        return;
      }
    }

    const std::shared_ptr<const AudioBuffer> currentBuffer = getBuffer();
    if (currentBuffer == nullptr) {
      output.zero(writeIndex, framesLeft);
      return;
    }

    const double resampleRatio = currentBuffer->getSampleRate() / outputSampleRate;

    if (interpolate || resampleRatio != 1.0 || hasFractionalPosition()) {
      renderInterpolated(output, writeIndex, framesLeft, rate * resampleRatio);
    } else {
      renderBlock(output, writeIndex, framesLeft);
    }
  }
}

void BufferProcessorBase::setProcessingDirection(double rate) {
  direction_ = rate > 0.0 ? BufferProcessingDirection::FORWARD : BufferProcessingDirection::REVERSE;
}

bool BufferProcessorBase::shouldProcessFurther() {
  if (!atBoundary()) {
    return true; // Keep going
  }

  handleBoundary();

  // Check if we should loop
  return !shouldStop();
}

void BufferProcessorBase::renderBlock(
    DSPAudioBuffer &output,
    size_t &writeIndex,
    size_t &framesLeft) {
  const size_t toCopy = std::min(remainingInContiguousBlock(), framesLeft);

  if (toCopy > 0) {
    const AudioBuffer *buffer = getBuffer().get();
    const size_t readIndex = currentIndex();

    if (direction_ == BufferProcessingDirection::REVERSE) {
      for (size_t ch = 0; ch < output.getNumberOfChannels(); ++ch) {
        output.getChannel(ch)->copyReverse(*buffer->getChannel(ch), readIndex, writeIndex, toCopy);
      }
    } else {
      output.copy(*buffer, readIndex, writeIndex, toCopy);
    }

    consume(toCopy);
    writeIndex += toCopy;
    framesLeft -= toCopy;
  }

  if (!shouldProcessFurther()) {
    output.zero(writeIndex, framesLeft);
    framesLeft = 0;
  }
}

void BufferProcessorBase::renderInterpolated(
    DSPAudioBuffer &output,
    size_t &writeIndex,
    size_t &framesLeft,
    double rate) {
  const size_t numChannels = output.getNumberOfChannels();
  while (framesLeft > 0) {
    const CursorState state = advance(rate);
    if (state.atEndOfBuffer) {
      output.zero(writeIndex, framesLeft);
      framesLeft = 0;
      return;
    }

    const AudioBuffer *currentBuffer = getBuffer().get();
    for (size_t ch = 0; ch < numChannels; ++ch) {
      auto destination = output.getChannel(ch)->span();
      auto source = currentBuffer->getChannel(ch)->span();
      if (state.isCrossBuffer) {
        auto nextSource = getNextBuffer()->getChannel(ch)->span();
        const float currentSample = source[state.index];
        const float nextSample = nextSource[state.nextIndex];
        destination[writeIndex] = currentSample + state.factor * (nextSample - currentSample);
      } else {
        destination[writeIndex] =
            dsp::linearInterpolate(source, state.index, state.nextIndex, state.factor);
      }
    }

    writeIndex++;
    framesLeft--;

    if (atBoundary()) {
      if (!shouldProcessFurther()) {
        output.zero(writeIndex, framesLeft);
        framesLeft = 0;
      }
      return;
    }
  }
}
}; // namespace audioapi
