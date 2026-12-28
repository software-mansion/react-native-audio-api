#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/BufferProcessingDirection.h>
#include <audioapi/core/sources/buffer/BufferProcessorBase.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/Macros.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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
      renderInterpolated(output, *currentBuffer, writeIndex, framesLeft, rate * resampleRatio);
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
    const AudioBuffer &currentBuffer,
    size_t &writeIndex,
    size_t &framesLeft,
    double rate) {
  const size_t numChannels = output.getNumberOfChannels();
  while (framesLeft > 0) {
    const size_t blockFrames =
        framesInBlock(rate, std::min<size_t>(framesLeft, RENDER_QUANTUM_SIZE));
    if (blockFrames > 0) {
      interpolateBlock(output, currentBuffer, writeIndex, blockFrames, rate);
      spendFrameBudget(static_cast<double>(blockFrames) * std::fabs(rate));
      writeIndex += blockFrames;
      framesLeft -= blockFrames;
      continue;
    }

    const CursorState state = advance(rate);
    if (state.atEndOfBuffer) {
      output.zero(writeIndex, framesLeft);
      framesLeft = 0;
      return;
    }

    for (size_t ch = 0; ch < numChannels; ++ch) {
      auto destination = output.getChannel(ch)->span();
      auto source = currentBuffer.getChannel(ch)->span();
      if (state.isCrossBuffer) {
        auto nextSource = getNextBuffer()->getChannel(ch)->span();
        destination[writeIndex] =
            dsp::linearInterpolate(source[state.index], nextSource[state.nextIndex], state.factor);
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

size_t BufferProcessorBase::framesInBlock(double rate, size_t maxFrames) const {
  const auto [start, end, frameBudget] = blockRange();
  // In both directions a frame is interpolated with the one above it, so the last one can't start
  // a pair.
  const double lastFrame = static_cast<double>(end) - 1.0;
  if (position_ >= lastFrame) {
    return 0;
  }
  const double framesToEdge =
      rate < 0.0 ? position_ - static_cast<double>(start) : lastFrame - position_;
  // Without slack, rounding could carry the last position past the edge.
  constexpr double ROUNDING_SLACK = 1e-3;
  const double frames = (std::min(framesToEdge, frameBudget) - ROUNDING_SLACK) / std::fabs(rate);
  return frames > 0.0 ? static_cast<size_t>(std::min(frames, static_cast<double>(maxFrames))) : 0;
}

void BufferProcessorBase::interpolateBlock(
    DSPAudioBuffer &output,
    const AudioBuffer &source,
    size_t writeIndex,
    size_t frames,
    double rate) {
  std::array<uint32_t, RENDER_QUANTUM_SIZE> indices;
  std::array<float, RENDER_QUANTUM_SIZE> factors;

  for (uint32_t i = 0; i < static_cast<uint32_t>(frames); ++i) {
    const double position = position_ + static_cast<double>(i) * rate;
    const auto index = static_cast<uint32_t>(position);
    indices[i] = index;
    factors[i] = static_cast<float>(position - static_cast<double>(index));
  }
  position_ += static_cast<double>(frames) * rate;

  for (size_t ch = 0; ch < output.getNumberOfChannels(); ++ch) {
    const float *in = source.getChannel(ch)->span().data();
    float *out = output.getChannel(ch)->span().data() + writeIndex;
    for (size_t i = 0; i < frames; ++i) {
      out[i] = dsp::linearInterpolate(in[indices[i]], in[indices[i] + 1], factors[i]);
    }
  }
}
}; // namespace audioapi
