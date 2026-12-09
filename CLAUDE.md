# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Repository Overview

`react-native-audio-api` is a high-performance Web Audio API-compatible audio engine for React Native, maintained by Software Mansion. It provides audio playback, recording, DSP processing, and real-time analysis across iOS, Android, and Web.

## Architecture

### Monorepo Structure

```
packages/react-native-audio-api/   # Main library
packages/react-native-audio-worklets/ # Worklet nodes extension (builds on StableAPI.h)
apps/common-app/                   # Example RN app
apps/fabric-example/               # New Architecture example app
packages/audiodocs/                # Public API documentation
packages/internaldocs/             # Local engine-internal docs (not published)
packages/custom-node-generator/    # Code generation tooling
```

### Layers (from JS to hardware)

1. **TypeScript API** (`src/`) — node implementations (`src/core/`), browser passthrough (`src/web-core/`), platform system APIs (`src/system/`), TurboModule specs (`src/specs/`), hooks, events, utils
2. **C++ Engine** (`common/cpp/audioapi/`) — node engine (`core/`), incremental/OS decoding (`decoding/`), SIMD DSP (`dsp/`), JSI HostObjects, audio events, third-party wrappers (`libs/` — FFmpeg, miniaudio, etc.), prebuilt binaries (`external/`)
3. **Android Native** (`android/`) — CMake + Gradle, Kotlin module, C++ JNI glue (`src/main/cpp/`), Oboe 1.9.3 audio I/O
4. **iOS Native** (`ios/audioapi/ios/`) — Objective-C++ (`.mm`), CocoaPods (`RNAudioAPI.podspec`), CoreAudio I/O

### Key Architectural Patterns

- **JSI**: Audio nodes are exposed as C++ JSI HostObjects — no bridge serialization
- **Audio Thread Safety**: Real-time audio processing happens on a dedicated audio thread; JS-side calls must not block it
- **Dual Platform**: TypeScript code has separate paths for React Native (native engine) and Web (delegates to browser Web Audio API)
- **New Architecture Ready**: Supports both old Bridge and new TurboModules/Fabric
- **Optional FFmpeg**: Audio decoding via FFmpeg can be conditionally compiled out
- **Audio Worklets**: JavaScript runs on the audio thread via React Native Worklets
- **Notification-Driven Foreground Service (Android)**: `NotificationRegistry.showNotification` → `ForegroundServiceManager.subscribe` → `CentralizedForegroundService`; service lifetime follows notification visibility, never recorder/player state. The library manifest is empty — consuming apps declare the `<service>` (Expo plugin `withAudioAPI.ts` or manually), where `android:stopWithTask` (plugin option `androidFSStopWithTask`) decides whether the service and an in-progress recording survive task removal. The recording notification's swipe policy (`dismissible` option) is fixed when the notification is built and travels as an extra of its delete intent, so `RecordingNotificationReceiver` keeps no state of its own: a pinned notification is re-posted after a swipe (Android 14+ lets users swipe `setOngoing(true)` notifications; 13 honours the flag; 12 and older pin every foreground-service notification), a dismissible one stops the recording through the same path as the stop action
- **JS-Independent Recorder Control**: `RecordingSessionManager` (`core/inputs/RecordingSessionManager.h`, injected into `AudioRecorder`) admits one recording session per process: a recorder claims the one-slot `weak_ptr` in `start()`, releases it in `endSession()` (under `controlMutex_`, only after `consumers_.detach()` has closed its consumers, so a consumer listed on two recorders is never closed after the next session prepared it; compared by owner, and no `shared_ptr` to a recorder is ever dropped under the manager's mutex, so no recorder destructor runs there: `occupant()` locks the slot under the mutex but hands its copy out of the lock; held until `release()`, not until the `weak_ptr` expires, because a destroyed recorder still closes its consumers after its last owner is gone), and hands over what a stop wrote with `saveRecording(session, …)`, which keeps only the newest session's recording. `RecordingSessionManager::global()` is the process's manager; `ActiveRecorderHandle` (`global()` over it) holds a manager, not inherits one. The two APIs do not overlap: the manager exposes only session-wise calls (`claim` / `release` / `saveRecording` / `consumeLastRecordingResult` / `isRecordingOngoing`), the handle only what acts on the active recorder (`currentState` / `pause` / `resume` / `rerouteInput` / `stopAndReturn…`), and the manager's `occupant()`, the one bridge between them, is private with the handle as its only friend. Android notification actions reach it through static-JNI `NativeRecorderControl` (no HybridData/React context — the reverse of `NativeFileInfo`). iOS `setAudioSessionActivity(false)` stops a live recording through the same handle before deactivating the session. The manager's mutex is a leaf: the handle's forwards copy the occupant under it (`occupant()`) and call the recorder unlocked, so no query waits behind a start's route wait or a stop's file close. The JS HostObject calls its own recorder, never the handle. `pause` / `resume` / `stopAndReturnState` / `currentState` return `RecorderState` (`core/inputs/RecorderState.h`, Kotlin ordinal mirror) so `RecordingNotificationReceiver` can render from that value. With `nativePauseControl: false` (read live from the notification state) pause/resume skip the recorder and only emit their events; the app renders `paused` through `show()`. `stopAndReturnInfo` returns the recorder's file-info `Result` (JS `stop`). Every successful stop with paths (JS, native, a failed reroute, the recorder's destructor) is kept consume-once for `AudioRecorder.consumeLastRecordingResult()`; `AudioRecorder.isRecordingOngoing()` probes a session that outlived the UI
- **Recorder consumers**: `RecorderConsumers` (`core/inputs/RecorderConsumers.h`, the recorder's `consumers_`) keeps every consumer as an `AudioConsumer` (`core/AudioConsumer.h`, named for what it does, not for the recorder, so another producer can feed the same consumers later: prepare / consume / close per session, `reprepare` on a format change — close + prepare by default, overridden by `AudioFileWriter` to keep its file — never concurrent, never on the audio thread; `consume` returns its error for `RecorderConsumers` to report as `RECORDER_ERROR`, so no consumer holds the error event; `invalidate()`, empty by default, drops JS-owned references and is called from `~AudioConsumerHostObject` on the JS thread) fed by one effects worker; the audio thread only copies into a pool slot. The file writer is in the same list but session-owned (a new one per session, typed alias `file_`): `detach` unlists it unclosed and `finalize` closes it with no mutex held, because stop needs its `FileInfo`. A consumer whose stream ends in a value derives from `ProducingAudioConsumer<Output>`; its owner calls `takeOutput()` after the stop. `AudioRecorder` exposes `addConsumer` / `removeConsumer`; No consumer is created by `AudioRecorderHostObject`: TS builds each one and adds it with `addConsumer` — `onAudioReady` through the installer's global `__createAudioReadyConsumer` (an `AudioRecorderCallback` in an `AudioConsumerHostObject`; the TS recorder keeps it and its event subscription in one record), `connect` through the adapter node's `consumer` getter (`RecorderAdapterNodeHostObject`). The adapter is split in two (`core/sources/RecorderAdapterNode.h`): `RecorderAdapterConsumer`, an `AudioConsumer` that owns the rings and resampler and renders them, and `RecorderAdapterNode`, a plain `AudioNode` that calls its consumer's `render()`; they share only the consumer, so the recorder never extends a graph node's lifetime Extensions add their own consumers: `AudioConsumerHostObject` (`HostObjects/AudioConsumerHostObject.h`, exported through `StableAPI.h`; its out-of-line destructor is the key function that keeps cross-library `getHostObject` casts working, and it calls `invalidate()`) is what the public TS `AudioRecorder.addConsumer` / `removeConsumer` take; `AudioConsumer` is exported from `react-native-audio-api` for extension classes to subclass (e.g. `RecorderWorklet` in react-native-audio-worklets, a UI-worklet level/spectrum consumer built on the same `UIWorkletSnapshots` core as `WorkletNode`). The TS base class's `consumer` field is `@internal` (stripped from published types), so a subclass keeps its own typed reference to its HostObject
- **Android input device routing**: `AudioInputRouter`, private to `AudioRouting` and reached only through its methods (`AudioSystem.routing.acquireInputRoute()` etc.), owns the selected capture device and the acquire/release count a recorder balances around its stream, under one lock that also decides when the Bluetooth link may be torn down; `InputDevices` answers which inputs exist and which external mic to prefer when nothing is selected (stateless), and `CaptureRerouter` runs the reroutes the router starts itself off the main thread (the C++ recorder holds each acquired route as a `RouteLease`, a `std::unique_ptr` alias in `core/inputs/RouteLease.h` whose deleter calls the platform release, `releaseInputRoute` on Android); `BluetoothScoLink` brings a headset mic's SCO link up and tears it down (the platform only does that for the communication device). The C++ recorder reaches the router through static-JNI `NativeInputRouting`, and the router reaches the recorder back through `NativeInputRouting.rerouteActiveCapture`
- **Android communication session**: `system/session/CommunicationSession.kt` owns the `inCommunication` state (mode preference, voice-communication focus, `MODE_IN_COMMUNICATION`, the device request) and does its own API-31 gating; `AudioSession` only marshals calls onto the main thread and maps results. Keep new session state there, not on `AudioSession`
- **Android communication device**: `system/CommunicationRoute.kt` is the only caller of `setCommunicationDevice` / `clearCommunicationDevice` (12+). It holds two requests, the session's (speaker / earpiece, from `CommunicationSession`) and a recording's (the headset's SCO device, from `BluetoothScoLink`); the recording wins, the session's request is kept meanwhile and re-applied when the recording withdraws, and the device is cleared only when neither holds one. Every request is applied again even when already held (link recovery relies on it for capture; a session request re-asserts a route another app took); only withdrawing a session request that is not held is skipped. Below 12 there is no communication device and no session, so `BluetoothScoLink` keeps the legacy `startBluetoothSco` path
- **Android JS options**: strings from JS (`AndroidAudioMode`, `CommunicationDevice`, `AudioFocusType` in `system/session/SessionOptions.kt`, `PermissionStatus`, `RouteChangeReason`) are Kotlin enums mirroring the TS unions; `AudioAPIModule` parses them on the way in and components never compare raw strings
- **Android route events**: `system/routing/AudioRouteEvents.kt` is the one subscription to the system's route events (device added/removed, communication-device change on 12+, the SCO audio state broadcast), delivered on the main thread. It only reports; `system/RouteEventDispatch.kt`, built by `AudioSystem`, decides which components hear each event (`AudioRouting`, which acts through `AudioInputRouter` and emits the JS `routeChange`, and `AudioSession` for `CommunicationSession`), so `AudioRouting` and `AudioSession` never reference each other. Components never register their own system listeners. Every system subscription is a `SystemSubscription` (`system/SystemSubscription.kt`: idempotent `register` / `unregister`; `BroadcastSubscription` wraps a receiver); `AudioSystem` registers the route events and the components' module-lifetime `subscriptions` and unregisters them as one list, and `AudioSession` toggles the volume receiver itself
- **Android system layout**: `system/AudioSystem.kt` is the process-wide `object` (Android's audio resources are per process): `initialize(context, artworkLoader)`, called by the host's Kotlin side before install, builds `notifications` (`notification/AudioNotifications`), `session` (`session/AudioSession`: focus, `CommunicationSession`, volume, main-thread posting) and `routing` (`routing/AudioRouting`: input router, route-event dispatch, `devicesInfo`) and sets up `NativeFileInfo`, first cleaning up what an earlier `initialize` left; `cleanup()` (idempotent, `@Synchronized` with `initialize`) stops a live recording (`NativeRecorderControl.stop()`), then releases notifications (the foreground service), session, subscriptions, routing and the communication route. Its `@JvmStatic` methods are what the C++ `AndroidAudioSystem` calls, taking JS names (parsed into the Kotlin enums), blocking the native thread on a `CompletableFuture` until the main or notification thread answers (`awaitAnswer` in `com/swmansion/audioapi/utils/ThreadUtils.kt`, the counterpart of iOS `runOnMainThread` in `ios/utils/IOSUtils.h`), and throwing on failure. `AndroidAudioSystem::invalidate()` (from `~AudioAPIRuntime`, idempotent) runs `cleanup()` over JNI only while it is still the live instance, outside its mutex; every later call of that instance fails in its one call path (`callKotlin`) without reaching Kotlin, as `IOSAudioSystem` fails once its components are emptied. `AudioAPIModule` is an RN adapter: it calls `AudioSystem.initialize` in `install` and, in `invalidate`, `mHybridData.resetNative()`, and answers the permission methods from its own `AudioPermissions` with RN's `Promise`. `AudioSystem` and the components it builds take the application `Context`, never `ReactApplicationContext`; the shapes C++ reads are `system/AudioDeviceDescription` / `AudioDevicesDescription` (read, and the notification options written, in `AndroidAudioSystem.cpp`, as `IOSAudioSystem.mm` does on iOS; the generic call helpers are `android/utils/JniUtils`) (`session/` and `routing/` return `AudioDeviceInfo` / `AudioRouting.DevicesInfo`). `AudioPermissions` (`system/AudioPermissions.kt`, through the current `ComponentActivity`'s `activityResultRegistry`) is built by `AudioAPIModule` itself and is not part of `AudioSystem`, as on iOS, so a permission call works before `install()`. The one React type left in `system/` is `ArtworkLoader` (RN's Fresco pipeline and native-modules thread, built by the module and handed to `AudioSystem.initialize`); `AudioNotifications.post` is how anything reaches that thread, and notification options arrive as a plain `Map<String, Any?>` (JSON-like values: String, Boolean, Double, nested string maps), read with casts. Dependencies point one way (routing → session). Every Kotlin event to JS goes through `AudioEventEmitter` (`system/AudioEventEmitter.kt`, `emit(event, body)`) → static native `AudioSystem.broadcastEvent` → the C++ `AndroidAudioSystem`'s process-wide event sink (its static `currentRegistry_`: the newest instance's `IAudioEventHandlerRegistry`, cleared by its `invalidate()` / destructor only if still its own, under a mutex; events with no sink are dropped); nothing in `system/` references `AudioAPIModule`. Receivers and the foreground service, which Android can start before `initialize`, use `AudioSystem.notificationsIfReady`. A host other than RN does the same two steps: `AudioSystem.initialize` from its Kotlin side, `AudioAPIRuntime(…, std::in_place_type<AndroidAudioSystem>)` from its C++ side. Classes named in JNI descriptors (`NativeInputRouting`, `NativeRecorderControl`, `NativeFileInfo`, `AudioSystem`, `AudioDeviceDescription`, `AudioDevicesDescription`) and in app manifests (`CentralizedForegroundService`) must stay in `system/`
- **Platform system calls (`__AudioManager`)**: the audio session, devices and notifications reach JS through `AudioManagerHostObject` (`HostObjects/system/`), installed as `__AudioManager` over the host's `AudioSystem` (`common/cpp/audioapi/system/AudioSystem.h`, its values in `SystemTypes.h` and `SystemError.h`, converted from and to JS by `HostObjects/system/SystemTypesParser`; the closed option sets (`IOSCategory`, `IOSMode`, `IOSOption`, `AudioFocusType`, `AndroidAudioMode`, `CommunicationDevice`, `NotificationType`) are C++ enums named by their `JsNames` tables, so an unknown name throws at the JS boundary, iOS maps the session ones to `AVAudioSession` values in `ios/system/AudioSessionOptions` and the notification type in `NotificationRegistry` and Android hands their JS names over JNI to the mirroring Kotlin enums; `IOSAudioSystem`, `AndroidAudioSystem` → the Kotlin `AudioSystem` object). The HostObject alone makes promises: every call runs on its one serial lane (detached at teardown, so a reload never waits on it) and the platform returns a `SystemResult<T>`, hopping to and waiting for the thread it needs (iOS `dispatch_sync` to main, Android a `CompletableFuture` on main or the notification thread, the latter bounded at 10 s because RN's queue drops posts silently). Permissions are not on `AudioSystem`: a request waits on a dialog, so they are TurboModule methods settled with the framework's promise (iOS `AudioAPIModule.mm` over the stateless `AudioPermissions`, Android `AudioAPIModule.kt` over its own `AudioPermissions`), each platform resolving the JS `PermissionStatus` name; a non-RN host provides its own. `SystemError` (`system/SystemError.h`, with `SystemResult`) becomes a JS error with its `name` (set by the HostObject on every platform with `withErrorName`: `SessionActivationError` for `setAudioSessionActivity`, `AudioApiError` for `showNotification` / `hideNotification`; native cannot make it an `instanceof` the TS class) and its `nativeError` (an iOS `NSUnderlyingErrorKey`, named by `AudioAPIError`) as `nativeErrorInfo`. In TS, `src/system` managers take their backend in the constructor from `system/backend.ts` (the installed globals) or `system/backend.web.ts` (browser stand-ins); there is no separate web implementation. The TurboModule keeps `install`, `isFfmpegEnabled`, the Android asset read and the four permission methods, and each platform module is otherwise an RN adapter over `AudioAPIRuntime` (`common/cpp/audioapi/AudioAPIRuntime.h`), which builds the event registry and the platform system (its type passed as `std::in_place_type<…>`), installs the globals and, from its destructor, calls `AudioSystem::invalidate()` (pure virtual); a host supplies only the runtime, its `JsThreadInvoker` and the system type, and tears down by dropping it. iOS `IOSAudioSystem` owns `AudioSessionManager`, `AudioEngine`, `SystemNotificationManager` and `NotificationRegistry` (they reach each other and the event registry through what it hands them, never through the module) and fails every call after `invalidate()`
- **JS values held by C++ are `RuntimeBound`**: `jsi/RuntimeBound.h` keeps a `jsi::Function`/`jsi::Object` in a store owned by its runtime's global object (not `setRuntimeData`, which React Native below 0.81 lacks), destroys it at runtime teardown and empties every handle, so a handle can outlive the runtime and be destroyed on any thread. Promises (`jsi/JsiPromise.h`) and the event registry hold only handles; never store a plain `jsi::Function` in a C++ object (see `thread-safety-itc`)
- **Testable C++ dependencies**: consumers take interface types (`std::shared_ptr<I…>`); construct concrete implementations only at platform bootstrap. Example: audio event registry (use `IAudioEventHandlerRegistry` more often than `AudioEventHandlerRegistry`).

### Native Module Entry Points

- iOS: `ios/audioapi/ios/AudioAPIModule.mm`
- Android: `android/src/main/java/com/swmansion/audioapi/AudioAPIModule.kt`
- TurboModule spec: `src/specs/NativeAudioAPIModule.ts`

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
