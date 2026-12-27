#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/OscillatorNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <cmath>
#include <limits>
#include <memory>
#include <utility>

namespace audioapi {

OscillatorNode::OscillatorNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const OscillatorOptions &options)
    : AudioScheduledSourceNode(context, options), type_(options.type) {
  const float nyquistFrequency = dsp::getNyquistFrequency(context->getSampleRate());
  frequencyParam_ = std::make_shared<AudioParam>(
      options.frequency, -nyquistFrequency, nyquistFrequency, context->getSampleRate());
  detuneParam_ = std::make_shared<AudioParam>(
      options.detune,
      -static_cast<float>(OCTAVE_RANGE) * LOG2_MOST_POSITIVE_SINGLE_FLOAT,
      static_cast<float>(OCTAVE_RANGE) * LOG2_MOST_POSITIVE_SINGLE_FLOAT,
      context->getSampleRate());
  computedFrequencyParam_ = std::make_shared<CompositeAudioParam<combineOscFrequency>>(
      -nyquistFrequency, nyquistFrequency, context->getSampleRate(), frequencyParam_, detuneParam_);
  if (options.periodicWave) {
    periodicWave_ = options.periodicWave;
  } else {
    periodicWave_ = context->getBasicWaveForm(type_);
  }
}

std::shared_ptr<AudioParam> OscillatorNode::getFrequencyParam() const {
  return frequencyParam_;
}

std::shared_ptr<AudioParam> OscillatorNode::getDetuneParam() const {
  return detuneParam_;
}

void OscillatorNode::setType(
    OscillatorType type,
    std::shared_ptr<PeriodicWave> basicWave,
    Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  type_ = type;
  replacePeriodicWave(std::move(basicWave), disposer);
}

void OscillatorNode::setPeriodicWave(
    std::shared_ptr<PeriodicWave> periodicWave,
    Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  replacePeriodicWave(std::move(periodicWave), disposer);
  type_ = OscillatorType::CUSTOM;
}

void OscillatorNode::replacePeriodicWave(
    std::shared_ptr<PeriodicWave> periodicWave,
    Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) {
  disposer.dispose(std::exchange(periodicWave_, std::move(periodicWave)));
}

void OscillatorNode::processNode(const RenderQuantum &quantum) {
  size_t startOffset = 0;
  size_t offsetLength = 0;

  updatePlaybackInfo(quantum.startFrame, audioBuffer_, quantum.frames, startOffset, offsetLength);

  if (!isPlaying() && !isStopScheduled()) {
    audioBuffer_->zero();
    return;
  }

  auto computedFreqSpan =
      computedFrequencyParam_->processARateParam(quantum)->getChannel(0)->span();

  const auto tableSize = static_cast<double>(periodicWave_->getPeriodicWaveSize());
  const auto invTableSize = 1.0 / tableSize;
  const auto tableScale = periodicWave_->getScale();
  const auto numChannels = audioBuffer_->getNumberOfChannels();

  auto channelSpan = audioBuffer_->getChannel(0)->span();
  double currentPhase = phase_;
  float tableFrequency = std::numeric_limits<float>::quiet_NaN();
  WaveTableSource tables{};

  for (size_t i = startOffset; i < startOffset + offsetLength; ++i) {
    auto detunedFrequency = computedFreqSpan[i];
    auto phaseIncrement = detunedFrequency * tableScale;

    if (detunedFrequency != tableFrequency) {
      tableFrequency = detunedFrequency;
      tables = periodicWave_->getWaveDataForFundamentalFrequency(tableFrequency);
    }

    channelSpan[i] = periodicWave_->getSample(tables, currentPhase, phaseIncrement);

    currentPhase += static_cast<double>(phaseIncrement);
    // Enough for a step of up to one table, which is every step of a wave made at this rate.
    if (currentPhase >= tableSize) {
      currentPhase -= tableSize;
    } else if (currentPhase < 0.0) {
      currentPhase += tableSize;
    }
  }

  // A wave from a lower-rate context can step over several tables at once. The lookup masks its
  // index, so catching up once per quantum is enough to keep the phase from growing without bound.
  phase_ = currentPhase - std::floor(currentPhase * invTableSize) * tableSize;

  for (size_t ch = 1; ch < numChannels; ++ch) {
    audioBuffer_->getChannel(ch)->copy(*audioBuffer_->getChannel(0));
  }
  handleStopScheduled();
}

} // namespace audioapi
