#pragma once

#include <NitroAudioAPI/HybridAudioAPIInstallerSpec.hpp>
#include <jsi/jsi.h>

#include <memory>

namespace audioapi {
class EventDispatcher;
} // namespace audioapi

namespace margelo::nitro::nitroaudioapi {

/// Starts the platform's `AudioSystem`, which also cleans up after the runtime before a reload:
/// NitroUI tells nobody when a runtime ends. Each platform defines it.
void initializeAudioSystem(const std::shared_ptr<::audioapi::EventDispatcher> &dispatcher);

class HybridAudioAPIInstaller final : public HybridAudioAPIInstallerSpec {
 public:
  struct Class {
    using Base = HybridAudioAPIInstallerSpec::Class;
    static constexpr const char *name = "AudioAPIInstaller";
    static const std::shared_ptr<const HybridClass> &get();
  };

  /// Never called: `Class` registers `installIntoRuntime` under this name, as a raw method is the
  /// only one that gets the runtime.
  bool install() override;

  facebook::jsi::Value installIntoRuntime(
      facebook::jsi::Runtime &runtime,
      const facebook::jsi::Value &thisValue,
      const facebook::jsi::Value *args,
      size_t count);

 protected:
  const std::shared_ptr<const HybridClass> &getHybridClass() override {
    return Class::get();
  }
};

} // namespace margelo::nitro::nitroaudioapi
