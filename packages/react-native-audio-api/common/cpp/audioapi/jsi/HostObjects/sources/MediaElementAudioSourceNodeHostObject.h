#pragma once

#include <audioapi/core/AudioContext.h>
#include <audioapi/core/sources/MediaElementAudioSourceNode.h>
#include <audioapi/jsi/HostObjects/AudioNodeHostObject.h>
#include <memory>

namespace audioapi {

class MediaElementAudioSourceNodeHostObject : public AudioNodeHostObject {
 public:
  explicit MediaElementAudioSourceNodeHostObject(const std::shared_ptr<AudioContext> &context)
      : AudioNodeHostObject(
            context,
            std::make_unique<MediaElementAudioSourceNode>(context->getSampleRate())) {}
};

} // namespace audioapi
