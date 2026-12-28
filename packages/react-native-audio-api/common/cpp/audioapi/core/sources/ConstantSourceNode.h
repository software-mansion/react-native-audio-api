#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>

#include <memory>

namespace audioapi {

struct ConstantSourceOptions;

class ConstantSourceNode : public AudioScheduledSourceNode {
 public:
  explicit ConstantSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const ConstantSourceOptions &options);

  [[nodiscard]] std::shared_ptr<AudioParam> getOffsetParam() const;

 protected:
  void processNode(const RenderQuantum &quantum) override;
  bool runParamsBeforeStart(const RenderQuantum &quantum) override;

 private:
  const std::shared_ptr<AudioParam> offsetParam_;
};
} // namespace audioapi
