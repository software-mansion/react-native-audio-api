#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/effects/StereoPannerNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/utils/Constants.h>

#include <cmath>
#include <memory>
#include <numbers>

// https://webaudio.github.io/web-audio-api/#stereopanner-algorithm

namespace audioapi {

StereoPannerNode::StereoPannerNode(float sampleRate, const StereoPannerOptions &options)
    : AudioNode(sampleRate, options),
      panParam_(
          std::make_shared<AudioParam>(
              StereoPannerOptions::kDefaultPan,
              -1.0f,
              1.0f,
              sampleRate,
              options.pan)),
      outputBuffer_(
          std::make_shared<DSPAudioBuffer>(RENDER_QUANTUM_SIZE, kOutputChannelNumber, sampleRate)) {
}

std::shared_ptr<AudioParam> StereoPannerNode::getPanParam() const {
  return panParam_;
}

std::shared_ptr<DSPAudioBuffer> StereoPannerNode::getOutputBuffer() const {
  return outputBuffer_;
}

std::shared_ptr<DSPAudioBuffer> StereoPannerNode::getNegotiatedBuffer() const {
  return getInputBuffer();
}

void StereoPannerNode::setNegotiatedBuffer(const std::shared_ptr<DSPAudioBuffer> &buffer) {
  audioBuffer_ = buffer;
}

std::optional<size_t> StereoPannerNode::getOutputChannelNumber() const {
  return kOutputChannelNumber;
}

bool StereoPannerNode::processParamsOnly(const RenderQuantum &quantum) {
  panParam_->processKRateParam(quantum);
  return true;
}

void StereoPannerNode::processNode(const RenderQuantum &quantum) {

  auto panParamValues = panParam_->processARateParam(quantum)->getChannel(0)->span();

  auto outputLeft = outputBuffer_->getChannelByType(ChannelType::LEFT)->span();
  auto outputRight = outputBuffer_->getChannelByType(ChannelType::RIGHT)->span();

  // Input is mono
  if (audioBuffer_->getNumberOfChannels() == 1) {
    auto inputLeft = audioBuffer_->getChannelByType(ChannelType::MONO)->span();

    for (int i = 0; i < quantum.frames; i++) {
      const auto pan = std::clamp(panParamValues[i], -1.0f, 1.0f);
      const double x = (pan + 1.0) / 2;
      const auto angle = x * std::numbers::pi / 2;
      const auto input = inputLeft[i];

      outputLeft[i] = static_cast<float>(input * std::cos(angle));
      outputRight[i] = static_cast<float>(input * std::sin(angle));
    }
  } else { // Input is stereo
    auto inputLeft = audioBuffer_->getChannelByType(ChannelType::LEFT)->span();
    auto inputRight = audioBuffer_->getChannelByType(ChannelType::RIGHT)->span();

    for (int i = 0; i < quantum.frames; i++) {
      const auto pan = std::clamp(panParamValues[i], -1.0f, 1.0f);
      const double x = (pan <= 0 ? pan + 1.0 : pan);

      const auto angle = x * std::numbers::pi / 2;
      const auto gainL = std::cos(angle);
      const auto gainR = std::sin(angle);
      const auto inputL = inputLeft[i];
      const auto inputR = inputRight[i];

      if (pan <= 0) {
        outputLeft[i] = static_cast<float>(inputL + inputR * gainL);
        outputRight[i] = static_cast<float>(inputR * gainR);
      } else {
        outputLeft[i] = static_cast<float>(inputL * gainL);
        outputRight[i] = static_cast<float>(inputR + inputL * gainR);
      }
    }
  }
}

} // namespace audioapi
