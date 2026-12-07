---
name: turbo-modules
description: >
  TurboModule spec, JSI binding installation, and platform native module entry points. Use when
  adding a native method to NativeAudioAPIModule.ts, wiring a top-level HostObject through
  AudioAPIModuleInstaller, debugging "native module not found" or "undefined is not a function" for
  a global, or working on the install() bootstrap on iOS and Android.
  Trigger phrases: "native module not found", "install()", "NativeAudioAPIModule",
  "AudioAPIModuleInstaller", "JSI global", "TurboModule spec", "module bootstrap",
  "undefined is not a function".
---

# TurboModules and installation

Entry points: `src/specs/NativeAudioAPIModule.ts` (spec), `ios/audioapi/ios/AudioAPIModule.mm`,
`android/src/main/java/com/swmansion/audioapi/AudioAPIModule.kt`, and
`AudioAPIModuleInstaller.h`, which installs the JS globals declared in `src/AudioAPIModule/globals.d.ts`.

| Need | Goes through |
| --- | --- |
| Platform, session, permission, notification API | a TurboModule method |
| Audio processing object (context, node, recorder, decoder) | a HostObject installed as a global |

- A spec method must be mocked in `src/specs/NativeAudioAPIModule.web.ts`; `pnpm typecheck` fails
  otherwise.
- Keep an installer global's factory tolerant of missing arguments so an old JS bundle runs on a
  new binary.
- iOS: the AVAudioEngine is created lazily. Readers must nil-guard or call
  `createAudioEngineIfNeeded`; `restartAudioEngine` must not resurrect an engine without a graph.
- On reload, `invalidate` tears the engine down before HostObjects die: put teardown in cleanup
  paths, not destructors, and not inside methods that already hold the engine lock.
- Android events go through `buildPayloadFromJniMap`; a missing case silently becomes an empty
  payload. Add the case and match the iOS payload shape.
