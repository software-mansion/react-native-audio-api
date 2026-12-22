#include <audioapi/core/param/GeneralizedAudioParam.h>
#include <audioapi/core/utils/Constants.h>

#include <memory>
#include <utility>

namespace audioapi {

GeneralizedAudioParam::GeneralizedAudioParam(float minValue, float maxValue, float sampleRate)
    : minValue_(minValue),
      maxValue_(maxValue),
      outputBuffer_(std::make_shared<DSPAudioBuffer>(RENDER_QUANTUM_SIZE, 1, sampleRate)) {}

void GeneralizedAudioParam::finalizeARate(const RenderQuantum &quantum) {
  auto outputData = outputBuffer_->getChannel(0)->span();
  for (int i = 0; i < quantum.frames; ++i) {
    outputData[i] = clampToNominalRange(outputData[i]);
  }
  processedARateKey_ = std::pair(quantum.frames, quantum.startFrame);
}

} // namespace audioapi
