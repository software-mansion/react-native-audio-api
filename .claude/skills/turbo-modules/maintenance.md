# Maintenance — turbo-modules

> Used by `/pre-push-update` only — not loaded when the `turbo-modules` skill is active.

Review this skill when `pre-push-update` reports changes in:

| Path                                                       | What to check                                                  |
| ---------------------------------------------------------- | -------------------------------------------------------------- |
| `src/react-native/specs/NativeAudioAPIModule.ts`           | Spec interface — new methods, changed signatures               |
| `src/module/`                                      | `AudioAPINativeModule` mirrors the spec; registration flow     |
| `common/cpp/audioapi/AudioAPIModuleInstaller.h`            | New globals injected, new HostObjects installed                |
| `ios/audioapi/ios/react-native/AudioAPIModule.mm`                       | iOS install flow, new platform managers, new RCT_EXPORT_METHOD |
| `android/src/main/java/.../AudioAPIModule.kt`              | Android `install()`, new `external fun`, lifecycle changes     |
| `android/src/main/cpp/audioapi/android/react-native/AudioAPIModule.cpp` | New `registerNatives` entries                                  |

Update the **install flow diagram** when new globals are added to `injectJSIBindings`.
