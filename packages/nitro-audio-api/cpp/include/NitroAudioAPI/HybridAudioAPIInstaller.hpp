#pragma once

#include <NitroAudioAPI/HybridAudioAPIInstallerSpec.hpp>
#include <jsi/jsi.h>

#include <memory>

namespace margelo::nitro::nitroaudioapi {

/// Installs the audio API's JSI layer into a NitroUI runtime: `install()` is re-registered as a
/// raw JSI method, so it receives the runtime and installs the same globals React Native's
/// TurboModule installs.
class HybridAudioAPIInstaller final : public HybridAudioAPIInstallerSpec {
 public:
  struct Class {
    using Base = HybridAudioAPIInstallerSpec::Class;
    static constexpr const char *name = "AudioAPIInstaller";
    static const std::shared_ptr<const HybridClass> &get();
  };

  /// Unreachable: shadowed by the raw `install` registered in `Class::get()`.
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
