#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/AudioNode.h>
#include <audioapi/core/types/NodeOptions.h>

#include <cstddef>
#include <memory>

namespace audioapi {

class AudioDestinationNode : public AudioNode {
 public:
  explicit AudioDestinationNode(
      float sampleRate,
      const AudioDestinationOptions &options = AudioDestinationOptions())
      : AudioNode(sampleRate, options) {
    processableState_ = GraphObject::PROCESSABLE_STATE::ALWAYS_PROCESSABLE;
  }

  [[nodiscard]] bool isContextOutput() const final {
    return true;
  }

 protected:
  // Output normalization (peak limiting) is applied by the real-time audio
  // players (iOS / Android) just before the buffer is handed to the hardware,
  // NOT here. Doing it in the destination node would also rescale offline
  // renders (OfflineAudioContext), breaking Web Audio API spec conformance.
  void processNode(const RenderQuantum & /*quantum*/) final {}
};

} // namespace audioapi
