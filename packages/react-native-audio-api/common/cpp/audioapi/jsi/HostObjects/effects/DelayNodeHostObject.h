#pragma once

#include <audioapi/jsi/HostObjects/AudioNodeHostObject.h>

#include <memory>

namespace audioapi {
using namespace facebook;

struct DelayOptions;
class BaseAudioContext;
class AudioParamHostObject;
class DelayNode;

class DelayNodeHostObject : public AudioNodeHostObject {
 public:
  explicit DelayNodeHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      const DelayOptions &options);

  [[nodiscard]] size_t getMemoryPressure() const override;

  JSI_PROPERTY_GETTER_DECL(delayTime);

 private:
  DelayNode *const delayNode_;

  std::shared_ptr<AudioParamHostObject> delayTimeParam_;
};
} // namespace audioapi
