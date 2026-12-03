# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Repository Overview

`react-native-audio-api` is a high-performance Web Audio API-compatible audio engine for React Native, maintained by Software Mansion. It provides audio playback, recording, DSP processing, and real-time analysis across iOS, Android, and Web.

## Architecture

### Monorepo Structure

```
packages/react-native-audio-api/   # Main library
packages/react-native-audio-worklets/ # Worklet nodes extension (builds on StableAPI.h)
packages/nitro-audio-api/          # The same engine for NitroUI apps (links the library's shared sources)
apps/common-app/                   # Example RN app
apps/fabric-example/               # New Architecture example app
apps/nitro-example/                # Rhythm game on NitroUI over nitro-audio-api
packages/audiodocs/                # Public API documentation
packages/internaldocs/             # Local engine-internal docs (not published)
packages/custom-node-generator/    # Code generation tooling
```

### Layers (from JS to hardware)

1. **TypeScript API** (`src/`) — node implementations (`src/core/`), browser passthrough (`src/web-core/`), platform system APIs (`src/system/`), the React Native adapter (`src/react-native/`: TurboModule specs, `<Audio>` component), hooks, events, utils
2. **C++ Engine** (`common/cpp/audioapi/`) — node engine (`core/`), incremental/OS decoding (`decoding/`), SIMD DSP (`dsp/`), JSI HostObjects, audio events, third-party wrappers (`libs/` — FFmpeg, miniaudio, etc.), prebuilt binaries (`external/`)
3. **Android Native** (`android/`) — CMake + Gradle, Kotlin module, C++ JNI glue (`src/main/cpp/`), Oboe 1.9.3 audio I/O
4. **iOS Native** (`ios/audioapi/ios/`) — Objective-C++ (`.mm`), CocoaPods (`RNAudioAPI.podspec`), CoreAudio I/O

### Key Architectural Patterns

- **JSI**: Audio nodes are exposed as C++ JSI HostObjects — no bridge serialization
- **Audio Thread Safety**: Real-time audio processing happens on a dedicated audio thread; JS-side calls must not block it
- **NitroUI package** (`packages/nitro-audio-api`): ships the library's host-independent code to NitroUI. `shared/` and its Kotlin `system` directory are gitignored symlinks into `react-native-audio-api`, created on install by `prepare` (`scripts/shared-sources.js link`); `prepare` also builds its type declarations into `lib/typescript` (`pnpm build`); `pnpm pack:staged` packs from a staging copy (`scripts/pack.js`), and plain pack/publish is refused. It exports the library's hooks too: they reach the engine only through `src/hooks/AudioManager.ts` (`.web.ts` on web), never `../api`, which `check:host-independence` enforces. Its Nitro `AudioAPIInstaller` (C++, raw `install`) calls the platform `AudioAPIHost`; its `AudioSystem` (C++ `.mm` on iOS, Kotlin on Android) mirrors `AudioAPINativeModule` over the same managers; `src/NitroAudioAPIModule.ts` registers it. NitroUI's bundler scope-hoists every module into one script, which turns a top-level TS name into a global; the installer's JSI globals carry a `__` prefix so none collides (`check:host-independence` enforces it)
- **Dual Platform**: TypeScript code has separate paths for React Native (native engine) and Web (delegates to browser Web Audio API)
- **New Architecture Ready**: Supports both old Bridge and new TurboModules/Fabric
- **Optional FFmpeg**: Audio decoding via FFmpeg can be conditionally compiled out
- **Audio Worklets**: JavaScript runs on the audio thread via React Native Worklets
- **Notification-Driven Foreground Service (Android)**: `NotificationRegistry.showNotification` → `ForegroundServiceManager.subscribe` → `CentralizedForegroundService`; service lifetime follows notification visibility, never recorder/player state. The library manifest is empty — consuming apps declare the `<service>` (Expo plugin `withAudioAPI.ts` or manually), where `android:stopWithTask` (plugin option `androidFSStopWithTask`) decides whether the service and an in-progress recording survive task removal. The recording notification's swipe policy (`dismissible` option) is fixed when the notification is built and travels as an extra of its delete intent, so `RecordingNotificationReceiver` keeps no state of its own: a pinned notification is re-posted after a swipe (Android 14+ lets users swipe `setOngoing(true)` notifications; 13 honours the flag; 12 and older pin every foreground-service notification), a dismissible one stops the recording through the same path as the stop action
- **JS-Independent Recorder Control**: `RecordingSessionManager` (`core/inputs/RecordingSessionManager.h`, injected into `AudioRecorder`) admits one recording session per process: a recorder claims the one-slot `weak_ptr` in `start()`, releases it in `endSession()` (under `controlMutex_`, only after `consumers_.detach()` has closed its consumers, so a consumer listed on two recorders is never closed after the next session prepared it; compared by owner, and no `shared_ptr` to a recorder is ever dropped under the manager's mutex, so no recorder destructor runs there: `occupant()` locks the slot under the mutex but hands its copy out of the lock; held until `release()`, not until the `weak_ptr` expires, because a destroyed recorder still closes its consumers after its last owner is gone), and hands over what a stop wrote with `saveRecording(session, …)`, which keeps only the newest session's recording. `RecordingSessionManager::global()` is the process's manager; `ActiveRecorderHandle` (`global()` over it) holds a manager, not inherits one. The two APIs do not overlap: the manager exposes only session-wise calls (`claim` / `release` / `saveRecording` / `consumeLastRecordingResult` / `isRecordingOngoing`), the handle only what acts on the active recorder (`currentState` / `pause` / `resume` / `rerouteInput` / `stopAndReturn…`), and the manager's `occupant()`, the one bridge between them, is private with the handle as its only friend. Android notification actions reach it through static-JNI `NativeRecorderControl` (no HybridData/React context — the reverse of `NativeFileInfo`). iOS `setAudioSessionActivity(false)` stops a live recording through the same handle before deactivating the session. The manager's mutex is a leaf: the handle's forwards copy the occupant under it (`occupant()`) and call the recorder unlocked, so no query waits behind a start's route wait or a stop's file close. The JS HostObject calls its own recorder, never the handle. `pause` / `resume` / `stopAndReturnState` / `currentState` return `RecorderState` (`core/inputs/RecorderState.h`, Kotlin ordinal mirror) so `RecordingNotificationReceiver` can render from that value. With `nativePauseControl: false` (read live from the notification state) pause/resume skip the recorder and only emit their events; the app renders `paused` through `show()`. `stopAndReturnInfo` returns the recorder's file-info `Result` (JS `stop`). Every successful stop with paths (JS, native, a failed reroute, the recorder's destructor) is kept consume-once for `AudioRecorder.consumeLastRecordingResult()`; `AudioRecorder.isRecordingOngoing()` probes a session that outlived the UI
- **Android input device routing**: `AudioInputRouter`, private to `AudioRouting` and reached only through its methods (`AudioSystem.routing.acquireInputRoute()` etc.), owns the selected capture device and the acquire/release count a recorder balances around its stream, under one lock that also decides when the Bluetooth link may be torn down; `InputDevices` answers which inputs exist and which external mic to prefer when nothing is selected (stateless), and `CaptureRerouter` runs the reroutes the router starts itself off the main thread (the C++ recorder holds each acquired route as a `RouteLease`, a `std::unique_ptr` alias in `core/inputs/RouteLease.h` whose deleter calls the platform release, `releaseInputRoute` on Android); `BluetoothScoLink` brings a headset mic's SCO link up and tears it down (the platform only does that for the communication device). The C++ recorder reaches the router through static-JNI `NativeInputRouting`, and the router reaches the recorder back through `NativeInputRouting.rerouteActiveCapture`
- **Android communication session**: `system/session/CommunicationSession.kt` owns the `inCommunication` state (mode preference, voice-communication focus, `MODE_IN_COMMUNICATION`, the device request) and does its own API-31 gating; `AudioSession` only marshals calls onto the main thread and maps results. Keep new session state there, not on `AudioSession`
- **Android communication device**: `system/CommunicationRoute.kt` is the only caller of `setCommunicationDevice` / `clearCommunicationDevice` (12+). It holds two requests, the session's (speaker / earpiece, from `CommunicationSession`) and a recording's (the headset's SCO device, from `BluetoothScoLink`); the recording wins, the session's request is kept meanwhile and re-applied when the recording withdraws, and the device is cleared only when neither holds one. Every request is applied again even when already held (link recovery relies on it for capture; a session request re-asserts a route another app took); only withdrawing a session request that is not held is skipped. Below 12 there is no communication device and no session, so `BluetoothScoLink` keeps the legacy `startBluetoothSco` path
- **Android JS options**: strings from JS (`AndroidAudioMode`, `CommunicationDevice`, `AudioFocusType` in `system/session/SessionOptions.kt`, `PermissionStatus`, `RouteChangeReason`) are Kotlin enums mirroring the TS unions; `AudioAPIModule` parses them on the way in and components never compare raw strings
- **Android route events**: `system/routing/AudioRouteEvents.kt` is the one subscription to the system's route events (device added/removed, communication-device change on 12+, the SCO audio state broadcast), delivered on the main thread. It only reports; `system/RouteEventDispatch.kt`, built by `AudioSystem`, decides which components hear each event (`AudioRouting`, which acts through `AudioInputRouter` and emits the JS `routeChange`, and `AudioSession` for `CommunicationSession`), so `AudioRouting` and `AudioSession` never reference each other. Components never register their own system listeners. Every system subscription is a `SystemSubscription` (`system/SystemSubscription.kt`: idempotent `register` / `unregister`; `BroadcastSubscription` wraps a receiver); `AudioSystem` registers the route events and the components' module-lifetime `subscriptions` and unregisters them as one list, and `AudioSession` toggles the volume receiver itself
- **Android system layout**: `system/AudioSystem.kt` is wiring only: it builds `notifications` (`notification/AudioNotifications`), `session` (`session/AudioSession`: focus, `CommunicationSession`, volume, main-thread posting) and `routing` (`routing/AudioRouting`: input router, route-event dispatch, `devicesInfo`), and `cleanup()` releases notifications (the foreground service), session, subscriptions, routing, then the communication route. `initialize` also sets up `NativeFileInfo`; `AudioAPIModule` only calls `AudioSystem.initialize` / `cleanup`. `AudioSystem` and the components it builds take the application `Context`, never `ReactApplicationContext`; `session/` and `routing/` return `AudioDeviceInfo` / `AudioRouting.DevicesInfo`, described host-independently by `routing/AudioDeviceDescription` and converted by each host (`AudioDeviceDescriptions` next to `AudioAPIModule`; nitro-audio-api's `HybridAudioSystem`, which compiles `system/` through a symlink, so nothing in `system/` may import the root package). `system/` imports nothing from React Native (`check:host-independence`); React's side sits in the root package, built by the module: `AudioPermissions` / `PermissionRequestListener` (RN's current `PermissionAwareActivity` is the only way to ask on demand, and the answer settles a JS `Promise`) and `FrescoArtworkLoader` (RN's Fresco pipeline and native-modules thread, handed to `AudioSystem.initialize` as the `system/notification/ArtworkLoader` interface). Notifications take `NotificationOptions` (`Map<String, Any?>`; the module passes `ReadableMap.toHashMap()`). Dependencies point one way (routing → session). Every Kotlin event to JS goes through `AudioEventEmitter` (`system/AudioEventEmitter.kt`, `emit(event, body)`, forwarded through static-JNI `NativeAudioEvents` to `AudioAPIHost`, dropped while no host has installed the API); no Kotlin class holds `AudioAPIModule`. Receivers and the foreground service, which Android can start before `initialize`, use `AudioSystem.notificationsIfReady`. Classes named in JNI descriptors (`NativeInputRouting`, `NativeRecorderControl`, `NativeFileInfo`, `NativeAudioEvents`) and in app manifests (`CentralizedForegroundService`) must stay in `system/`
- **Recorder consumers**: `RecorderConsumers` (`core/inputs/RecorderConsumers.h`, the recorder's `consumers_`) keeps every consumer as an `AudioConsumer` (`core/AudioConsumer.h`, named for what it does, not for the recorder, so another producer can feed the same consumers later: prepare / consume / close per session, `reprepare` on a format change — close + prepare by default, overridden by `AudioFileWriter` to keep its file — never concurrent, never on the audio thread; `consume` returns its error for `RecorderConsumers` to report as `RECORDER_ERROR`, so no consumer holds the error event; `invalidate()`, empty by default, drops JS-owned references and is called from `~AudioConsumerHostObject` on the JS thread) fed by one effects worker; the audio thread only copies into a pool slot. The file writer is in the same list but session-owned (a new one per session, typed alias `file_`): `detach` unlists it unclosed and `finalize` closes it with no mutex held, because stop needs its `FileInfo`. A consumer whose stream ends in a value derives from `ProducingAudioConsumer<Output>`; its owner calls `takeOutput()` after the stop. `AudioRecorder` exposes `addConsumer` / `removeConsumer`; No consumer is created by `AudioRecorderHostObject`: TS builds each one and adds it with `addConsumer` — `onAudioReady` through the installer's global `__createAudioReadyConsumer` (an `AudioRecorderCallback` in an `AudioConsumerHostObject`; the TS recorder keeps it and its event subscription in one record), `connect` through the adapter node's `consumer` getter (`RecorderAdapterNodeHostObject`). The adapter is split in two (`core/sources/RecorderAdapterNode.h`): `RecorderAdapterConsumer`, an `AudioConsumer` that owns the rings and resampler and renders them, and `RecorderAdapterNode`, a plain `AudioNode` that calls its consumer's `render()`; they share only the consumer, so the recorder never extends a graph node's lifetime Extensions add their own consumers: `AudioConsumerHostObject` (`HostObjects/AudioConsumerHostObject.h`, exported through `StableAPI.h`; its out-of-line destructor is the key function that keeps cross-library `getHostObject` casts working, and it calls `invalidate()`) is what the public TS `AudioRecorder.addConsumer` / `removeConsumer` take; `AudioConsumer` is exported from `react-native-audio-api` for extension classes to subclass (e.g. `RecorderWorklet` in react-native-audio-worklets, a UI-worklet level/spectrum consumer built on the same `UIWorkletSnapshots` core as `WorkletNode`). The TS base class's `consumer` field is `@internal` (stripped from published types), so a subclass keeps its own typed reference to its HostObject
- **JS values held by C++ are `RuntimeBound`**: `jsi/RuntimeBound.h` keeps a `jsi::Function`/`jsi::Object` in a store owned by its runtime's global object (not `setRuntimeData`, which React Native below 0.81 lacks), destroys it at runtime teardown and empties every handle, so a handle can outlive the runtime and be destroyed on any thread. Promises (`jsi/JsiPromise.h`) and the event registry hold only handles; never store a plain `jsi::Function` in a C++ object (see `thread-safety-itc`)
- **Testable C++ dependencies**: consumers take interface types (`std::shared_ptr<I…>`); construct concrete implementations only at platform bootstrap. Example: audio event registry (use `IAudioEventHandlerRegistry` more often than `AudioEventHandlerRegistry`).

### Native Module Entry Points

- iOS: `ios/audioapi/ios/react-native/AudioAPIModule.mm` (React Native adapter) over `ios/audioapi/ios/AudioAPIHost.mm` (host-independent: engine, session, notifications, event registry)
- Android: `android/src/main/java/com/swmansion/audioapi/AudioAPIModule.kt` + `android/src/main/cpp/audioapi/android/react-native/AudioAPIModule.cpp` (React Native adapter) over `android/src/main/cpp/audioapi/android/AudioAPIHost.cpp` (process-wide event registry); Kotlin system events reach JS through static-JNI `system/NativeAudioEvents`, never through the module
- TurboModule spec: `src/react-native/specs/NativeAudioAPIModule.ts`
- React Native code lives only in folders named `react-native/` (C++, Objective-C++, TypeScript) and in the Kotlin root package `com.swmansion.audioapi`; everything else is shared with other hosts (`check:host-independence`)

## Web Resources

The following URLs can be fetched without approval and are useful during development:

| URL                                                                | When to use                                                                         |
| ------------------------------------------------------------------ | ----------------------------------------------------------------------------------- |
| https://webaudio.github.io/web-audio-api/                          | Web Audio API W3C spec — parameter defaults, processing semantics, error conditions |
| https://developer.mozilla.org/en-US/docs/Web/API/Web_Audio_API     | MDN — friendlier spec reference, examples                                           |
| https://en.cppreference.com/                                       | C++ standard library reference — containers, algorithms, atomics, memory model      |
| https://reactnative.dev/docs/the-new-architecture/pure-cxx-modules | RN New Architecture — TurboModules, JSI, fbjni patterns                             |

Fetch these proactively when implementing a new node (to check spec compliance), when using an unfamiliar C++ stdlib class, or when working on the TurboModule / JSI installation layer.

## Autonomous Parallelization

Claude MUST decide independently whether to parallelize work and run subagents — do not wait for the user to ask. Default to parallel execution whenever tasks are independent.

**Web research**: When a task requires fetching or summarizing content from multiple URLs, or searching for information across multiple topics, launch parallel `general-purpose` or `Explore` subagents — one per source/topic. Each agent fetches, filters, and returns only the relevant excerpt. Never fetch URLs sequentially when they are independent.

**Codebase exploration**: When investigating a bug or implementing a feature that spans multiple layers (TypeScript + HostObject + C++ node + iOS + Android), launch parallel `Explore` agents to read each layer simultaneously rather than reading files one by one.

**Skill updates**: When `pre-push-update` identifies multiple skill files to review, use parallel background agents to update them simultaneously.

The user expects Claude to make these parallelization decisions without being prompted. Spawning a subagent costs less than waiting for sequential work.

## Golden Reference Implementations

When implementing anything new, mirror structure and style from these proven files. Ask the agent to explain any intentional deviation.

| Task                         | Reference file(s)                                                       |
| ---------------------------- | ----------------------------------------------------------------------- |
| New C++ effect/analysis node | `common/cpp/audioapi/core/effects/GainNode.h` + `.cpp`                  |
| New JSI HostObject           | `common/cpp/audioapi/HostObjects/effects/GainNodeHostObject.h` + `.cpp` |
| New scheduled source node    | `common/cpp/audioapi/core/sources/OscillatorNode.h` + `.cpp`            |
| New TypeScript API class     | `packages/react-native-audio-api/src/core/GainNode.ts`                  |

### Writing Expressive Code

Before adding or modifying source code, read and follow `.claude/skills/expressive-code/SKILL.md`. This applies to every coding task.

---

## Skills

Detailed skill files live in `.claude/skills/`. Each skill lives in its own directory as `<name>/SKILL.md` and is auto-loaded by Claude Code based on YAML frontmatter trigger phrases. Consult the relevant skill before starting work in that area.

| Skill directory                   | Domain                                                                           |
| --------------------------------- | -------------------------------------------------------------------------------- |
| `host-objects/`                   | C++ JSI HostObject layer — creating and maintaining HostObjects                  |
| `audio-nodes/`                    | C++ audio node engine — implementing and connecting audio nodes                  |
| `turbo-modules/`                  | TurboModule/JSI wiring — spec → native → HostObject installation                 |
| `web-audio-api/`                  | Web Audio API spec conformance and browser passthrough layer                     |
| `build-compilation-dependencies/` | CMake, Gradle, podspec, prebuilt libraries                                       |
| `thread-safety-itc/`              | Audio thread safety, lock-free patterns, event system                            |
| `post-work-checks/`               | Ordered checklist to run after every change                                      |
| `flow/`                           | End-to-end feature implementation flow (tests + docs required)                   |
| `utilities/`                      | Shared DSP and C++/TS utility helpers                                            |
| `expressive-code/`                | Naming and comment style — self-documenting code, when to comment, anti-patterns |
| `writing-skills/`                 | How to write, structure, and maintain skill files                                |

See `.claude/README.md` for a full description of the Claude Code setup and the `/pre-push-update` command.

## Self-Modification Instructions

After completing any task, Claude MUST review whether any of the following apply and make the appropriate edits if so:

1. **New pattern discovered**: If a fix or investigation revealed a non-obvious pattern, invariant, or pitfall that is not yet documented in the relevant skill file, add a concise note to that skill file.

2. **Inconsistency found**: If a path, folder, or file mentioned in this CLAUDE.md or any skill file does not actually exist, correct the reference. If an important path exists in the repo but is not mentioned anywhere, add it to the relevant skill file or to this file.

3. **Outdated information**: If something described here contradicts reality (wrong command, moved file, renamed module), update it immediately — do not leave a known-wrong description in place.

4. **Skill gaps**: If work required knowledge that is not covered by any skill file, note it in the closest matching skill file or propose a new one.

5. **Skill quality issues**: When reading or modifying a skill file and noticing any of the following, fix them immediately — do not leave known-bad skill files in place:
   - Missing `Trigger phrases: "..."` label in the `description` (skill will not auto-load without it)
   - Cross-references using `.md` suffix (e.g. `audio-nodes.md`) instead of bare skill name (e.g. `audio-nodes`)
   - Stale cross-references to renamed or moved files
   - A skill body that exceeds 500 lines without moving verbose content to a supporting file

The goal is that these files stay accurate and grow more useful over time through incremental updates from real work, not just manual maintenance.
