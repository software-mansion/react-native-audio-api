#include <audioapi/core/param/GeneralizedAudioParam.h>
#include <audioapi/utils/Constants.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace audioapi {

GeneralizedAudioParam::GeneralizedAudioParam(float minValue, float maxValue, float sampleRate)
    : minValue_(minValue),
      maxValue_(maxValue),
      outputBuffer_(std::make_shared<DSPAudioBuffer>(RENDER_QUANTUM_SIZE, 1, sampleRate)) {}

void GeneralizedAudioParam::finalizeARate(const RenderQuantum &quantum) {
  auto outputData = outputBuffer_->getChannel(0)->span();
  // Locals, because writing floats could otherwise change the float members, which stops the
  // compiler from vectorizing.
  const float minValue = minValue_;
  const float maxValue = maxValue_;
  for (int i = 0; i < quantum.frames; ++i) {
    outputData[i] = std::clamp(outputData[i], minValue, maxValue);
  }
  processedARateKey_ = std::pair(quantum.frames, quantum.startFrame);
}

} // namespace audioapi
