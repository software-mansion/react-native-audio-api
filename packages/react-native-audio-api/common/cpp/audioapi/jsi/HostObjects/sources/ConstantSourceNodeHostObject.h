#pragma once

#include <audioapi/jsi/HostObjects/param/AudioParamHostObject.h>
#include <audioapi/jsi/HostObjects/sources/AudioScheduledSourceNodeHostObject.h>

#include <memory>

namespace audioapi {
using namespace facebook;

struct ConstantSourceOptions;
class BaseAudioContext;
class AudioParamHostObject;
class ConstantSourceNode;

class ConstantSourceNodeHostObject : public AudioScheduledSourceNodeHostObject {
 public:
  explicit ConstantSourceNodeHostObject(
      const std::shared_ptr<BaseAudioContext> &context,
      const ConstantSourceOptions &options);

  JSI_PROPERTY_GETTER_DECL(offset);

  [[nodiscard]] size_t getMemoryPressure() const override {
    return AudioNodeHostObject::getMemoryPressure() + kAudioParamBytes;
  }

 private:
  ConstantSourceNode *const constantSourceNode_;

  std::shared_ptr<AudioParamHostObject> offsetParam_;
};
} // namespace audioapi
