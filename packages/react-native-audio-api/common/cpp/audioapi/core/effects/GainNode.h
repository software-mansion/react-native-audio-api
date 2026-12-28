#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/AudioNode.h>
#include <audioapi/core/param/AudioParam.h>

#include <memory>

namespace audioapi {

struct GainOptions;

class GainNode : public AudioNode {
 public:
  explicit GainNode(float sampleRate, const GainOptions &options);

  [[nodiscard]] std::shared_ptr<AudioParam> getGainParam() const;

 protected:
  void processNode(const RenderQuantum &quantum) override;
  bool processParamsOnly(const RenderQuantum &quantum) override;

 private:
  const std::shared_ptr<AudioParam> gainParam_;
};

} // namespace audioapi
