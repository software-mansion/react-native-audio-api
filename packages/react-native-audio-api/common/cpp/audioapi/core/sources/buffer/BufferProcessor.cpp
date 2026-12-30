#include <audioapi/core/sources/buffer/BufferProcessor.h>

#include <cstddef>
#include <memory>
#include <utility>

namespace audioapi {

std::shared_ptr<AudioContent> BufferProcessor::exchangeContent(
    std::shared_ptr<AudioContent> content) {
  return reader_.exchangeContent(std::move(content));
}

void BufferProcessor::setLoop(bool loop) {
  rereadAhead();
  reader_.setLoop(loop);
}

void BufferProcessor::setLoopStart(double loopStart) {
  rereadAhead();
  reader_.setLoopStart(loopStart);
}

void BufferProcessor::setLoopEnd(double loopEnd) {
  rereadAhead();
  reader_.setLoopEnd(loopEnd);
}

void BufferProcessor::rereadAhead() {
  if (hasContent()) {
    reader_.rewind(static_cast<double>(stretcher_.giveBack()));
  }
}

bool BufferProcessor::process(
    DSPAudioBuffer &output,
    size_t startOffset,
    size_t frames,
    float speed,
    float pitchFactor) {
  if (stretcher_.isConfigured()) {
    if (speed == 0.0f) {
      output.zero(startOffset, frames);
      return false;
    }
    stretcher_.render(reader_, output, startOffset, frames, speed, pitchFactor);
  } else {
    reader_.render(output, startOffset, frames, speed);
  }
  return reader_.hasEnded() && stretcher_.heldFrames() == 0.0;
}

} // namespace audioapi
