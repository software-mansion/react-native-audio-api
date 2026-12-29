#include <audioapi/core/sources/buffer/BufferProcessor.h>

#include <cstddef>
#include <memory>
#include <utility>

namespace audioapi {

std::shared_ptr<AudioBuffer> BufferProcessor::exchangeBuffer(std::shared_ptr<AudioBuffer> buffer) {
  return reader_.exchangeBuffer(std::move(buffer));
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
  if (hasBuffer()) {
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
    stretcher_.render(reader_, output, startOffset, frames, speed, pitchFactor);
  } else {
    reader_.render(output, startOffset, frames, speed);
  }
  return reader_.hasEnded() && stretcher_.heldFrames() == 0.0;
}

} // namespace audioapi
