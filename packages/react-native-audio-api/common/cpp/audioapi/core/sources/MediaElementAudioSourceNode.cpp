#include <audioapi/core/sources/MediaElementAudioSourceNode.h>
#include <audioapi/types/NodeOptions.h>

#include <memory>

namespace audioapi {

MediaElementAudioSourceNode::MediaElementAudioSourceNode(float sampleRate)
    : AudioNode(sampleRate, AudioNodeOptions()) {}

// simple bypass
void MediaElementAudioSourceNode::processNode(const RenderQuantum & /*quantum*/) {}

} // namespace audioapi
