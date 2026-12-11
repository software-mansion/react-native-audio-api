#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/AudioNodeHostObject.h>

#include <memory>

namespace audioapi {
using namespace facebook;

class AudioDestinationNodeHostObject : public AudioNodeHostObject {
 public:
  explicit AudioDestinationNodeHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      const AudioDestinationOptions &options = AudioDestinationOptions())
      : AudioNodeHostObject(
            context,
            std::make_unique<AudioDestinationNode>(context->getSampleRate(), options),
            options) {}
};

} // namespace audioapi
