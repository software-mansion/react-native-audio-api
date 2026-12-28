#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/AudioListener.h>
#include <audioapi/core/effects/PannerNode.h>
#include <audioapi/core/effects/PannerSpatialization.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/utils/Constants.h>

#include <cmath>
#include <memory>
#include <utility>

namespace audioapi {

namespace {

using panner::DEG_180;
using panner::DEG_90;
using panner::Vec3;

std::shared_ptr<AudioParam>
createPannerParam(float defaultValue, float initialValue, float sampleRate) {
  return std::make_shared<AudioParam>(
      defaultValue,
      MOST_NEGATIVE_SINGLE_FLOAT,
      MOST_POSITIVE_SINGLE_FLOAT,
      sampleRate,
      initialValue);
}

} // namespace

PannerNode::PannerNode(
    float sampleRate,
    std::shared_ptr<AudioListener> listener,
    const PannerOptions &options)
    : AudioNode(sampleRate, options),
      listener_(std::move(listener)),
      positionXParam_(
          createPannerParam(PannerOptions::kDefaultPosition, options.positionX, sampleRate)),
      positionYParam_(
          createPannerParam(PannerOptions::kDefaultPosition, options.positionY, sampleRate)),
      positionZParam_(
          createPannerParam(PannerOptions::kDefaultPosition, options.positionZ, sampleRate)),
      orientationXParam_(
          createPannerParam(PannerOptions::kDefaultOrientationX, options.orientationX, sampleRate)),
      orientationYParam_(
          createPannerParam(PannerOptions::kDefaultOrientationY, options.orientationY, sampleRate)),
      orientationZParam_(
          createPannerParam(PannerOptions::kDefaultOrientationZ, options.orientationZ, sampleRate)),
      panningModel_(options.panningModel),
      distanceModel_(options.distanceModel),
      refDistance_(options.refDistance),
      maxDistance_(options.maxDistance),
      rolloffFactor_(options.rolloffFactor),
      coneInnerAngle_(options.coneInnerAngle),
      coneOuterAngle_(options.coneOuterAngle),
      coneOuterGain_(options.coneOuterGain),
      outputBuffer_(
          std::make_shared<DSPAudioBuffer>(RENDER_QUANTUM_SIZE, kOutputChannelNumber, sampleRate)) {
}

void PannerNode::processNode(const RenderQuantum &quantum) {
  if (audioBuffer_ == nullptr || listener_ == nullptr) {
    outputBuffer_->zero();
    return;
  }

  const bool monoInput = audioBuffer_->getNumberOfChannels() == 1;

  listener_->processForQuantum(quantum);

  const auto posX = positionXParam_->processARateParam(quantum)->getChannel(0)->span();
  const auto posY = positionYParam_->processARateParam(quantum)->getChannel(0)->span();
  const auto posZ = positionZParam_->processARateParam(quantum)->getChannel(0)->span();
  const auto orientX = orientationXParam_->processARateParam(quantum)->getChannel(0)->span();
  const auto orientY = orientationYParam_->processARateParam(quantum)->getChannel(0)->span();
  const auto orientZ = orientationZParam_->processARateParam(quantum)->getChannel(0)->span();

  const auto listenerPosX = listener_->positionXValues();
  const auto listenerPosY = listener_->positionYValues();
  const auto listenerPosZ = listener_->positionZValues();
  const auto listenerForwardX = listener_->forwardXValues();
  const auto listenerForwardY = listener_->forwardYValues();
  const auto listenerForwardZ = listener_->forwardZValues();
  const auto listenerUpX = listener_->upXValues();
  const auto listenerUpY = listener_->upYValues();
  const auto listenerUpZ = listener_->upZValues();

  auto outputLeft = outputBuffer_->getChannelByType(ChannelType::LEFT)->span();
  auto outputRight = outputBuffer_->getChannelByType(ChannelType::RIGHT)->span();

  auto inputLeftSpan = monoInput ? audioBuffer_->getChannelByType(ChannelType::MONO)->span()
                                 : audioBuffer_->getChannelByType(ChannelType::LEFT)->span();
  auto inputRightSpan =
      monoInput ? inputLeftSpan : audioBuffer_->getChannelByType(ChannelType::RIGHT)->span();

  // Equal-power is the only supported panning model.
  (void)panningModel_;

  for (int i = 0; i < quantum.frames; ++i) {
    const auto idx = static_cast<size_t>(i);
    const Vec3 sourcePosition{.x = posX[idx], .y = posY[idx], .z = posZ[idx]};
    const Vec3 sourceOrientation{.x = orientX[idx], .y = orientY[idx], .z = orientZ[idx]};
    const Vec3 listenerPosition{
        .x = listenerPosX[idx], .y = listenerPosY[idx], .z = listenerPosZ[idx]};
    const Vec3 listenerForward{
        .x = listenerForwardX[idx], .y = listenerForwardY[idx], .z = listenerForwardZ[idx]};
    const Vec3 listenerUp{.x = listenerUpX[idx], .y = listenerUpY[idx], .z = listenerUpZ[idx]};

    double azimuth =
        panner::computeAzimuth(sourcePosition, listenerPosition, listenerForward, listenerUp);

    azimuth = panner::clampAzimuth(azimuth);
    azimuth = panner::wrapAzimuth(azimuth);

    double x = 0.0;
    if (monoInput) {
      x = (azimuth + DEG_90) / DEG_180;
    } else if (azimuth <= 0.0) {
      x = (azimuth + DEG_90) / DEG_90;
    } else {
      x = azimuth / DEG_90;
    }

    const double gainL = std::cos(x * panner::PI / 2.0);
    const double gainR = std::sin(x * panner::PI / 2.0);

    const double inputL = inputLeftSpan[idx];
    const double inputR = inputRightSpan[idx];

    double panLeft = 0.0;
    double panRight = 0.0;

    if (monoInput) {
      panLeft = inputL * gainL;
      panRight = inputL * gainR;
    } else if (azimuth <= 0.0) {
      panLeft = inputL + inputR * gainL;
      panRight = inputR * gainR;
    } else {
      panLeft = inputL * gainL;
      panRight = inputR + inputL * gainR;
    }

    const double distance = panner::computeDistance(sourcePosition, listenerPosition);
    const double distanceGain = panner::computeDistanceGain(
        distanceModel_, distance, refDistance_, maxDistance_, rolloffFactor_);
    const double coneGain = panner::computeConeGain(
        sourcePosition,
        listenerPosition,
        sourceOrientation,
        coneInnerAngle_,
        coneOuterAngle_,
        coneOuterGain_);
    const double totalGain = coneGain * distanceGain;

    outputLeft[idx] = static_cast<float>(totalGain * panLeft);
    outputRight[idx] = static_cast<float>(totalGain * panRight);
  }
}

} // namespace audioapi
