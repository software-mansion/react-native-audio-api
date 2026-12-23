---
name: turbo-modules
description: >
  TurboModule spec, JSI global installation and native module lifecycle of react-native-audio-api.
  Use when adding a native method to NativeAudioAPIModule.ts, adding or changing a JSI global in
  AudioAPIModuleInstaller, changing install() or invalidate() on iOS or Android, or sending a
  system event from Kotlin to JS. Trigger phrases: "NativeAudioAPIModule",
  "AudioAPIModuleInstaller", "JSI global", "TurboModule spec", "invalidate",
  "buildPayloadFromJniMap".
---

# TurboModules and installation

| Need | Goes through |
| --- | --- |
| Platform, session, permission, notification API | a method in `src/react-native/specs/NativeAudioAPIModule.ts` and in `AudioAPINativeModule` (`src/module/AudioAPIModule.ts`), implemented in the platform `AudioSystem` (`AudioSystem.mm`, `AudioSystem.kt`), which `AudioAPIModule.mm` / `.kt` only adapt to React Native (Android permissions: `AudioPermissions.kt`, owned by the module), and the web mock in `src/react-native/registerModule.web.ts` |
| Engine object (context, recorder, buffer, decoder) | a factory global in `AudioAPIModuleInstaller.h`, declared in `src/module/globals.d.ts` |

- Shared TS (`system/`, `core/`, `decoding/`, `encoding/`, `utils/`) never imports the
  TurboModule: it calls `audioAPIModule().native`, so the web build and other hosts (e.g. nitro)
  register their own module.
- `src/api.ts` and what it reaches never import `react-native` at runtime: other hosts load it.
  Registration and React components belong in React Native's entry, `src/index.ts`.
- Keep an installer global's factory tolerant of missing arguments, so an old JS bundle runs on a
  new binary.
- iOS: `AudioEngine` creates its AVAudioEngine lazily, on first node attach: nil-guard reads or
  call `createAudioEngineIfNeeded`.
- On reload, `invalidate` tears the engine down before HostObjects die: put engine teardown in the
  `cleanup` paths it calls, not in destructors, and not inside methods that already hold the
  engine lock.
- An Android system event with a body needs a case in `buildPayloadFromJniMap`
  (`JniEventPayloadParser.cpp`): without one the body is silently dropped (`EmptyPayload`). Match
  the iOS payload shape.
