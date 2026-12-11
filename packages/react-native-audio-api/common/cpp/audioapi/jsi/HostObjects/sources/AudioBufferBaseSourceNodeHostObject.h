#pragma once

#include <audioapi/jsi/HostObjects/sources/AudioScheduledSourceNodeHostObject.h>

#include <memory>

namespace audioapi {
using namespace facebook;

class AudioBufferBaseSourceNode;
struct BaseAudioBufferSourceOptions;
class AudioParamHostObject;

class AudioBufferBaseSourceNodeHostObject : public AudioScheduledSourceNodeHostObject {
 public:
  explicit AudioBufferBaseSourceNodeHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      std::unique_ptr<AudioNode> node,
      const BaseAudioBufferSourceOptions &options);
  ~AudioBufferBaseSourceNodeHostObject() override;
  DELETE_COPY_AND_MOVE(AudioBufferBaseSourceNodeHostObject);

  JSI_PROPERTY_GETTER_DECL(detune);
  JSI_PROPERTY_GETTER_DECL(playbackRate);
  JSI_PROPERTY_GETTER_DECL(onpositionchangedInterval);

  JSI_PROPERTY_SETTER_DECL(onpositionchanged);
  JSI_PROPERTY_SETTER_DECL(onpositionchangedInterval);

  JSI_HOST_FUNCTION_DECL(getInputLatency);
  JSI_HOST_FUNCTION_DECL(getOutputLatency);

 protected:
  AudioBufferBaseSourceNode *const bufferBaseSourceNode_;

  std::shared_ptr<AudioParamHostObject> detuneParam_;
  std::shared_ptr<AudioParamHostObject> playbackRateParam_;

  int onpositionchangedInterval_;
  double inputLatency_ = 0;
  double outputLatency_ = 0;
  bool pitchCorrection_;
  bool stretchHasBeenInit_ = false;

  /// Configures the node's stretcher for content of this shape, inline and only once
  void initStretch(int channelCount, float sampleRate);
};

} // namespace audioapi
