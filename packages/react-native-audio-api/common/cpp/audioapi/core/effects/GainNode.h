#pragma once

#include <audioapi/core/AudioNode.h>
#include <audioapi/core/AudioParam.h>
#include <audioapi/utils/AudioBuffer.hpp>

#include <memory>

namespace audioapi {

struct GainOptions;

class GainNode : public AudioNode {
 public:
  explicit GainNode(const std::shared_ptr<BaseAudioContext> &context, const GainOptions &options);

  [[nodiscard]] std::shared_ptr<AudioParam> getGainParam() const;

 protected:
  void processNode(BaseAudioContext &context, int framesToProcess) override;

 private:
  const std::shared_ptr<AudioParam> gainParam_;
};

} // namespace audioapi
