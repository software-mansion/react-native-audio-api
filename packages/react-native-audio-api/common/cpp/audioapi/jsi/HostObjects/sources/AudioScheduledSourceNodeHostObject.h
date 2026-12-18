#pragma once

#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/AudioNodeHostObject.h>

#include <audioapi/utils/Macros.h>
#include <memory>

namespace audioapi {
using namespace facebook;

class AudioScheduledSourceNode;

class AudioScheduledSourceNodeHostObject : public AudioNodeHostObject {
 public:
  explicit AudioScheduledSourceNodeHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      std::unique_ptr<AudioNode> node,
      const AudioScheduledSourceNodeOptions &options = AudioScheduledSourceNodeOptions());

  ~AudioScheduledSourceNodeHostObject() override;
  DELETE_COPY_AND_MOVE(AudioScheduledSourceNodeHostObject);

  JSI_PROPERTY_GETTER_DECL(hasEnded);
  JSI_PROPERTY_SETTER_DECL(onended);

  virtual JSI_HOST_FUNCTION_DECL(start);
  JSI_HOST_FUNCTION_DECL(stop);

 protected:
  AudioScheduledSourceNode *const scheduledSourceNode_;
};
} // namespace audioapi
