#include <audioapi/core/AudioListener.h>
#include <audioapi/core/utils/Constants.h>

#include <memory>

// https://webaudio.github.io/web-audio-api/#AudioListener

namespace audioapi {

namespace {

std::shared_ptr<AudioParam> makeListenerParam(float defaultValue, float sampleRate) {
  return std::make_shared<AudioParam>(
      defaultValue, MOST_NEGATIVE_SINGLE_FLOAT, MOST_POSITIVE_SINGLE_FLOAT, sampleRate);
}

} // namespace

AudioListener::AudioListener(float sampleRate)
    : positionXParam_(makeListenerParam(0.0f, sampleRate)),
      positionYParam_(makeListenerParam(0.0f, sampleRate)),
      positionZParam_(makeListenerParam(0.0f, sampleRate)),
      forwardXParam_(makeListenerParam(0.0f, sampleRate)),
      forwardYParam_(makeListenerParam(0.0f, sampleRate)),
      forwardZParam_(makeListenerParam(-1.0f, sampleRate)),
      upXParam_(makeListenerParam(0.0f, sampleRate)),
      upYParam_(makeListenerParam(1.0f, sampleRate)),
      upZParam_(makeListenerParam(0.0f, sampleRate)) {}

void AudioListener::processForQuantum(const RenderQuantum &quantum) {
  if (lastProcessedSampleFrame_.has_value() && *lastProcessedSampleFrame_ == quantum.startFrame) {
    return;
  }

  lastProcessedSampleFrame_ = quantum.startFrame;
  positionXValues_ = positionXParam_->processARateParam(quantum)->getChannel(0)->span();
  positionYValues_ = positionYParam_->processARateParam(quantum)->getChannel(0)->span();
  positionZValues_ = positionZParam_->processARateParam(quantum)->getChannel(0)->span();
  forwardXValues_ = forwardXParam_->processARateParam(quantum)->getChannel(0)->span();
  forwardYValues_ = forwardYParam_->processARateParam(quantum)->getChannel(0)->span();
  forwardZValues_ = forwardZParam_->processARateParam(quantum)->getChannel(0)->span();
  upXValues_ = upXParam_->processARateParam(quantum)->getChannel(0)->span();
  upYValues_ = upYParam_->processARateParam(quantum)->getChannel(0)->span();
  upZValues_ = upZParam_->processARateParam(quantum)->getChannel(0)->span();
}

} // namespace audioapi
