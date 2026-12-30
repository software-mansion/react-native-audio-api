#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/BufferReader.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/utils/Constants.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace audioapi {

std::shared_ptr<AudioBuffer> BufferReader::exchangeBuffer(std::shared_ptr<AudioBuffer> buffer) {
  return std::exchange(buffer_, std::move(buffer));
}

void BufferReader::seek(double time) {
  const float sampleRate = buffer_->getSampleRate();
  position_ = dsp::timeToFractionalFrames(std::min(time, getRangeEnd() / sampleRate), sampleRate);
}

void BufferReader::setFrameBudget(double frames) {
  // Slightly less, so that the rounding error left after counting down can't play one more frame.
  // Relative, because that error grows with the budget; enough for an hour of audio.
  constexpr double ROUNDING_SLACK = 1e-10;
  frameBudget_ = frames * (1.0 - ROUNDING_SLACK);
}

void BufferReader::setDuration(double duration) {
  setFrameBudget(dsp::timeToFractionalFrames(duration, buffer_->getSampleRate()));
}

double BufferReader::getRangeStart() const {
  const double loopStartFrame = dsp::timeToFractionalFrames(loopStart_, buffer_->getSampleRate());
  return loop_ && loopStartFrame >= 0 && loopStart_ < loopEnd_ ? loopStartFrame : 0.0;
}

double BufferReader::getRangeEnd() const {
  const auto bufferLength = static_cast<double>(buffer_->getSize());
  const double loopEndFrame = dsp::timeToFractionalFrames(loopEnd_, buffer_->getSampleRate());
  return loop_ && loopEndFrame > 0 && loopStart_ < loopEnd_ ? std::min(loopEndFrame, bufferLength)
                                                            : bufferLength;
}

BufferReader::PlaybackPoint BufferReader::pointBefore(double outputFrames) const {
  // Playback that ended backwards is in front of the range, but has not wrapped.
  if (outputFrames <= 0.0) {
    return {.position = position_, .loops = 0};
  }
  const double position = position_ - outputFrames * buffer_->getSampleRate() / outputSampleRate_;
  const double startFrame = std::floor(getRangeStart());
  const double loopLength = std::floor(getRangeEnd()) - startFrame;
  if (position >= startFrame || loopLength <= 0) {
    return {.position = position, .loops = 0};
  }
  // Before the first loop, playback can also have started ahead of the range.
  const int loops = static_cast<int>(std::min(
      static_cast<double>(unheardLoops_), std::ceil((startFrame - position) / loopLength)));
  return {.position = position + loops * loopLength, .loops = loops};
}

void BufferReader::rewind(double outputFrames) {
  const auto [position, loops] = pointBefore(outputFrames);
  position_ = position;
  unheardLoops_ -= loops;
  frameBudget_ += outputFrames * buffer_->getSampleRate() / outputSampleRate_;
}

double BufferReader::getHeardTime(double unheardFrames) const {
  const double position = std::max(pointBefore(unheardFrames).position, 0.0);
  return dsp::sampleFrameToTime(static_cast<int>(position), buffer_->getSampleRate());
}

int BufferReader::takeHeardLoops(double unheardFrames) {
  const int stillUnheard = pointBefore(unheardFrames).loops;
  const int heard = std::exchange(unheardLoops_, stillUnheard) - stillUnheard;
  return heard + std::exchange(settledLoops_, 0);
}

size_t
BufferReader::render(DSPAudioBuffer &output, size_t startOffset, size_t frames, double rate) {
  if (buffer_ == nullptr) {
    output.zero(startOffset, frames);
    return 0;
  }

  const double rangeStart = getRangeStart();
  const double rangeEnd = getRangeEnd();
  startFrame_ = static_cast<size_t>(rangeStart);
  endFrame_ = static_cast<size_t>(rangeEnd);
  isReverse_ = !(rate > 0.0);
  // Playing backwards from the end starts with the last frame, not one past it.
  if (rate < 0.0 && position_ >= rangeEnd && rangeEnd > rangeStart) {
    position_ = rangeEnd - 1.0;
  }
  // Spec: backwards from before the loop starts at its start.
  if (loop_ && rate < 0.0 && position_ < rangeStart) {
    position_ = rangeStart;
  }

  const double resampleRatio = buffer_->getSampleRate() / outputSampleRate_;
  const bool isCopy = std::fabs(rate) == 1.0 && resampleRatio == 1.0;

  size_t writeIndex = startOffset;
  size_t framesLeft = frames;
  while (framesLeft > 0) {
    // One step can cross a short loop several times.
    while (isAtBoundary()) {
      const double positionBefore = position_;
      // A degenerate loop range (e.g. loopStart past the buffer end) cannot move the cursor back
      // inside; bail out instead of spinning on the audio thread.
      if (!crossBoundary() || (isAtBoundary() && position_ == positionBefore)) {
        output.zero(writeIndex, framesLeft);
        return writeIndex - startOffset;
      }
    }

    // A copy would cut off the fraction of a position between two frames.
    if (isCopy && position_ == std::floor(position_)) {
      renderBlock(output, writeIndex, framesLeft);
    } else {
      renderInterpolated(output, writeIndex, framesLeft, rate * resampleRatio);
    }
  }

  return writeIndex - startOffset;
}

bool BufferReader::isAtBoundary() const {
  // Forwards, what comes before the loop is played on the way in.
  const double lowerEdge = isReverse_ ? static_cast<double>(startFrame_) : 0.0;
  return frameBudget_ <= 0.0 || position_ < lowerEdge ||
      position_ >= static_cast<double>(endFrame_);
}

bool BufferReader::crossBoundary() {
  if (!continuesPastBoundary()) {
    return false;
  }
  if (endFrame_ <= startFrame_) {
    return true;
  }

  const auto loopLength = static_cast<double>(endFrame_ - startFrame_);
  if (position_ >= static_cast<double>(endFrame_)) {
    position_ -= loopLength;
    unheardLoops_ += isReverse_ ? 0 : 1;
  } else if (position_ < static_cast<double>(startFrame_)) {
    position_ += loopLength;
    unheardLoops_ += isReverse_ ? 1 : 0;
  }
  return true;
}

void BufferReader::renderBlock(DSPAudioBuffer &output, size_t &writeIndex, size_t &framesLeft) {
  const auto readIndex = static_cast<size_t>(position_);
  // +1 in reverse because we read down to and including startFrame_
  const size_t framesToEdge = isReverse_ ? readIndex - startFrame_ + 1 : endFrame_ - readIndex;
  // Compared as doubles, since an infinite budget doesn't fit in a size_t.
  const auto framesToPlay =
      static_cast<size_t>(std::min(static_cast<double>(framesToEdge), std::ceil(frameBudget_)));
  const size_t frames = std::min(framesToPlay, framesLeft);

  if (isReverse_) {
    for (size_t ch = 0; ch < output.getNumberOfChannels(); ++ch) {
      output.getChannel(ch)->copyReverse(*buffer_->getChannel(ch), readIndex, writeIndex, frames);
    }
    position_ -= static_cast<double>(frames);
  } else {
    output.copy(*buffer_, readIndex, writeIndex, frames);
    position_ += static_cast<double>(frames);
  }
  frameBudget_ -= static_cast<double>(frames);
  writeIndex += frames;
  framesLeft -= frames;

  if (isAtBoundary() && !crossBoundary()) {
    output.zero(writeIndex, framesLeft);
    framesLeft = 0;
  }
}

void BufferReader::renderInterpolated(
    DSPAudioBuffer &output,
    size_t &writeIndex,
    size_t &framesLeft,
    double rate) {
  while (framesLeft > 0) {
    const size_t blockFrames =
        framesInBlock(rate, std::min<size_t>(framesLeft, RENDER_QUANTUM_SIZE));
    if (blockFrames > 0) {
      interpolateBlock(output, writeIndex, blockFrames, rate);
      writeIndex += blockFrames;
      framesLeft -= blockFrames;
      continue;
    }

    // At the edge of the range, one by one.
    const auto index = static_cast<size_t>(position_);
    const auto factor = static_cast<float>(position_ - static_cast<double>(index));
    size_t nextIndex = index + 1;
    if (nextIndex >= endFrame_) {
      nextIndex = loop_ ? startFrame_ : index;
    }
    for (size_t ch = 0; ch < output.getNumberOfChannels(); ++ch) {
      output.getChannel(ch)->span()[writeIndex] =
          dsp::linearInterpolate(buffer_->getChannel(ch)->span(), index, nextIndex, factor);
    }
    position_ += rate;
    frameBudget_ -= std::fabs(rate);
    ++writeIndex;
    --framesLeft;

    if (isAtBoundary()) {
      if (!crossBoundary()) {
        output.zero(writeIndex, framesLeft);
        framesLeft = 0;
      }
      return;
    }
  }
}

size_t BufferReader::framesInBlock(double rate, size_t maxFrames) const {
  // In both directions a frame is interpolated with the one above it, so the last one can't start
  // a pair.
  const double lastFrame = static_cast<double>(endFrame_) - 1.0;
  if (position_ >= lastFrame) {
    return 0;
  }
  const double framesToEdge =
      rate < 0.0 ? position_ - static_cast<double>(startFrame_) : lastFrame - position_;
  // Without slack, rounding could carry the last position past the edge.
  constexpr double ROUNDING_SLACK = 1e-3;
  const double frames = (std::min(framesToEdge, frameBudget_) - ROUNDING_SLACK) / std::fabs(rate);
  return frames > 0.0 ? static_cast<size_t>(std::min(frames, static_cast<double>(maxFrames))) : 0;
}

void BufferReader::interpolateBlock(
    DSPAudioBuffer &output,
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
  frameBudget_ -= static_cast<double>(frames) * std::fabs(rate);

  for (size_t ch = 0; ch < output.getNumberOfChannels(); ++ch) {
    const float *in = buffer_->getChannel(ch)->span().data();
    float *out = output.getChannel(ch)->span().data() + writeIndex;
    for (size_t i = 0; i < frames; ++i) {
      out[i] = dsp::linearInterpolate(in[indices[i]], in[indices[i] + 1], factors[i]);
    }
  }
}

} // namespace audioapi
