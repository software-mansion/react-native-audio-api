# Reference: Complete GainNode C++ Example

This file contains the full GainNode header and implementation, extracted from `SKILL.md` to keep the main skill file under budget.

## `GainNode.h`

```cpp
#pragma once
#include "audioapi/core/AudioNode.h"
#include "audioapi/core/AudioParam.h"

namespace audioapi {

class GainNode : public AudioNode {
 public:
  /// @note JS Thread only
  explicit GainNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const GainOptions &options);

  /// @note JS Thread only
  [[nodiscard]] std::shared_ptr<AudioParam> getGainParam() const;

 protected:
  /// @note Audio Thread only
  void processNode(BaseAudioContext &context, int framesToProcess) override;

 private:
  std::shared_ptr<AudioParam> gainParam_;
};

} // namespace audioapi
```

## `GainNode.cpp`

```cpp
GainNode::GainNode(
    const std::shared_ptr<BaseAudioContext> &context,
    const GainOptions &options)
    : AudioNode(context, options) {
  // Preallocate param — constructor is on JS thread, allocation OK
  gainParam_ = std::make_shared<AudioParam>(
      options.gain,
      -3.4028234663852886e+38f,
      3.4028234663852886e+38f,
      context);
}

void GainNode::processNode(BaseAudioContext &context, int framesToProcess) {
  // A-rate: per-sample gain values — no allocation, reuses preallocated buffer
  auto gainParamValues = gainParam_->processARateParam(context, framesToProcess);
  auto gainValues = gainParamValues->getChannel(0);

  for (size_t i = 0; i < audioBuffer_->getNumberOfChannels(); i++) {
    audioBuffer_->getChannel(i)->multiply(*gainValues, framesToProcess);
  }
}
```
