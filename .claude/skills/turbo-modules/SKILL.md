---
name: turbo-modules
description: >
  TurboModule spec, JSI binding injection, and platform native module entry points. Use when adding
  a new native method to NativeAudioAPIModule.ts, wiring a new top-level HostObject through
  AudioAPIModuleInstaller, debugging "native module not found" or "undefined is not a function"
  for a global, or understanding the install() bootstrap flow on iOS and Android.
  Trigger phrases: "native module not found", "install()", "NativeAudioAPIModule",
  "injectJSIBindings", "AudioAPIModuleInstaller", "JSI global", "TurboModule spec",
  "module bootstrap", "undefined is not a function".
---

# Skill: TurboModules & JSI Installation

## When to Use TurboModule vs HostObjects

**Rule**: if it needs `AVAudioSession`, `AudioManager`, `MediaSession`, or OS permissions → TurboModule. If it's audio processing → HostObject installed by `AudioAPIModuleInstaller`.

| Use TurboModule method                                                           | Use HostObject property/method                                                       |
| -------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------ |
| Platform system APIs (audio session, permissions, notifications, device routing) | All audio graph operations (create/connect/disconnect nodes, AudioParam, scheduling) |
| One-time initialization (`install`)                                              | Real-time playback control                                                           |
| Features that need native UI thread or system callbacks                          | Features that only need the JSI runtime                                              |
| Android-only or iOS-only behavior                                                | Cross-platform C++ engine behavior                                                   |

Most audio nodes do **not** need a TurboModule method — they are exposed entirely through JSI HostObjects injected by `injectJSIBindings`.

---

## Reference

- RN TurboModules (new arch): https://reactnative.dev/docs/the-new-architecture/pure-cxx-modules
- RN JSI: https://reactnative.dev/docs/the-new-architecture/architecture-glossary#javascript-interface-jsi
- fbjni (Android JNI bridge): https://github.com/facebookincubator/fbjni

---

## The Big Picture

Most audio functionality is exposed **not** through TurboModule method calls but through **JSI HostObjects** placed directly on the JS global object. The TurboModule's job is narrow:

1. Be available early via the standard RN module system
2. Provide `install()` — one synchronous call that injects HostObject factories onto `globalThis`
3. Expose platform-specific system APIs (audio session, permissions, notifications, devices) that cannot be done through pure JSI

```mermaid
flowchart TD
  A["JS: NativeAudioAPIModule.install()"]

  subgraph ios["iOS — AudioAPIModule.mm"]
    B["init AudioSessionManager · AudioEngine\nget jsi::Runtime* · CallInvoker"]
  end

  subgraph android["Android — AudioAPIModule.kt + .cpp"]
    C["JNI: initHybrid(…, context, artworkLoader)\nJNI: installNative()"]
  end

  D["AudioAPIRuntime(runtime, jsInvoker, in_place_type<System>).install()\n→ AudioAPIModuleInstaller::injectJSIBindings"]

  subgraph globals["globalThis — set by injectJSIBindings"]
    G["createAudioContext\ncreateOfflineAudioContext\ncreateAudioRecorder\ncreateAudioReadyConsumer\ncreateAudioBuffer\ncreateAudioDecoder\ncreateAudioFileUtils\nAudioEventEmitter HostObject"]
  end

  A --> ios
  A --> android
  ios --> D
  android --> D
  D --> globals
```

After `install()` returns, TypeScript code can call `globalThis.__createAudioContext(sampleRate)` and get back a HostObject — no serialization, no bridge round-trip. Every global the installers inject (`AudioAPIModuleInstaller`, `AudioWorkletsInstaller`, the WPT `jsi_install.cpp`) starts with `__`, so it cannot clash with app globals; declare it with the same name in `src/AudioAPIModule/globals.d.ts` (or the worklets `src/globals.d.ts`).

---

## TurboModule Spec (`src/specs/NativeAudioAPIModule.ts`)

Defines the TypeScript interface for the native module. Codegen (React Native's codegen) generates the native binding glue from this file.

```ts
interface Spec extends TurboModule {
  install(): boolean;                           // synchronous — MUST run first
  isFfmpegEnabled(): boolean;
  readAndroidReleaseAssetBytesAsBase64(assetPath: string): Promise<string>;
  requestRecordingPermissions(): Promise<PermissionStatus>;
  checkRecordingPermissions(): Promise<PermissionStatus>;
  requestNotificationPermissions(): Promise<PermissionStatus>;
  checkNotificationPermissions(): Promise<PermissionStatus>;
}

const NativeAudioAPIModule = TurboModuleRegistry.get<Spec>('AudioAPIModule')!;
```

The session, devices and notifications are not here: they go through the `__AudioManager` HostObject over the platform `AudioSystem` (see CLAUDE.md, "Platform system calls"). Permissions stay on the module because a request waits on a dialog, and the framework's own promise carries that wait — so no custom native promise type (the removed Android `NativePromise`) is needed.

**`install()` is synchronous** (`RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD` on iOS, `override fun install(): Boolean` on Android). It must complete before the app tries to use any audio API. It is called once during module bootstrap in `src/AudioAPIModule/index.ts`.

**Web mock** (`src/specs/NativeAudioAPIModule.web.ts`): on the web platform, the whole spec is mocked with no-ops and resolved promises (e.g. permissions always return `'Granted'`). This file replaces the native spec at bundle time for web builds.

---

## `AudioAPIRuntime` (`common/cpp/audioapi/AudioAPIRuntime.h`)

What a host builds, one per JS runtime: it creates the `AudioEventHandlerRegistry` from the host's `JsThreadInvoker`, the platform `AudioSystem` over that registry, its type named by a `std::in_place_type<IOSAudioSystem>` / `std::in_place_type<AndroidAudioSystem>` tag (a constructor cannot take explicit template arguments; a concept requires an `AudioSystem` constructible from the registry and any further arguments, which the runtime forwards: on Android the application `Context` and `ArtworkLoader` its Kotlin `AudioSystem` is built over), `install()` runs `AudioAPIModuleInstaller::injectJSIBindings` over them, and its destructor calls `AudioSystem::invalidate()` (pure virtual on the interface), so a host tears down by dropping it: RN iOS resets its `unique_ptr` in `invalidate`, RN Android calls `mHybridData.resetNative()` (destroying the hybrid now rather than at GC), a Nitro owner from its own destructor. `AndroidAudioSystem::invalidate()` removes its registry from the event map and runs its own Kotlin `AudioSystem`'s `cleanup()` over JNI, outside the map's mutex (a cleanup can emit events back through `broadcastEvent`). A host only supplies the runtime, the invoker, the system type (on Android with the `Context` and `ArtworkLoader` its Kotlin side passes down) and the moment it drops it; permissions stay with the host. Header-only and kept out of the prefab, like the installer it includes.

## `AudioAPIModuleInstaller` (`common/cpp/audioapi/AudioAPIModuleInstaller.h`)

The single C++ class that owns JSI injection. It is `#include`-d by both iOS (`.mm`) and Android (`.cpp`) native modules, keeping the injection logic platform-agnostic.

```cpp
class AudioAPIModuleInstaller {
 public:
  static void injectJSIBindings(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry);
};
```

Shared C++ never sees React Native's `CallInvoker`: it takes `JsThreadInvoker` (`jsi/JsThreadInvoker.h`, one method, `invokeAsync`). Each host wraps its own invoker once and passes the same object to the registry and the installer: React Native with `ReactJsThreadInvoker` (`react/ReactJsThreadInvoker.h`, the only shared header allowed to include `ReactCommon`), and the WPT harness with `SyncCallInvoker`.

Each `get*Function()` private method creates a `jsi::Function` via `jsi::Function::createFromHostFunction()`. The lambda captures the dependencies it needs (`jsInvoker`, `audioEventHandlerRegistry`) by value (shared_ptr). The header is header-only; there is no `.cpp`.

`RN_AUDIO_API_ENABLE_WORKLETS` is gone. `__createAudioContext` takes sample rate, an optional latency-hint string, and an optional Android output-profile string. It does not take a worklet runtime.

**Adding a new top-level global**: add a `static jsi::Function getCreateXxxFunction(...)` private method and a `setProperty("createXxx", ...)` call in `injectJSIBindings`. This is only needed for objects that JS creates directly (not objects created as properties of another HostObject).

**Construction-time options** (e.g. `new AudioRecorder({ androidInputPreset, iosVoiceProcessing })`) travel as positional args of these factory functions — there is no options object and no TurboModule method involved. Three rules:

- Parse defensively — `if (count > N && args[N].isBool())` — and keep the no-arg behavior as the default, so an older JS bundle against a newer binary still works.
- Update `src/AudioAPIModule/globals.d.ts` in the same change; it is the only type contract for these globals.
- Platform-specific options are passed to _both_ platforms and consumed by the `#ifdef ANDROID` branch in the HostObject constructor; the other platform ignores its counterpart. Name them with the platform prefix (`androidInputPreset`, `iosVoiceProcessing`) so the asymmetry is visible from JS.

---

## iOS Native Module (`AudioAPIModule.mm`)

Uses ObjC++ with `RCT_EXPORT_MODULE` and `RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD`. A plain `NSObject` (not `RCTEventEmitter`) and a pure React Native adapter: it holds only its `AudioAPIRuntime`, and nothing under `ios/audioapi/ios/system` or `core` imports it or React headers.

**`IOSAudioSystem`** (`system/IOSAudioSystem.{h,mm}`) is a thin per-runtime handle over the app's `sharedInstance` singletons (`AudioSessionManager`, `AudioEngine`, `SystemNotificationManager`, `NotificationRegistry`) and `IOSAudioPlatform` (`system/IOSAudioPlatform.{h,mm}`, `IOSAudioPlatform::shared()`), which holds the common `system/AudioClients` and hands its `eventSink()` to the two event-emitting singletons' `+sharedInstance`. Its constructor attaches the runtime's registry (`IOSAudioPlatform::shared().attach(...)`, which also calls `[SystemNotificationManager startObservingSystem]`) and keeps the lease. Components reach their siblings and their `AudioEventSink` through their initializers (`SystemNotificationManager initWithAudioEngine:audioSessionManager:eventSink:`, `NotificationRegistry` / `PlaybackNotification initWithEventSink:`) and emit with `_eventSink->broadcastEvent(event, payload)`; the sink is the platform's `AudioClients`, which reaches the current runtime and drops the event while none is attached. Only their `+sharedInstance` factories reference the platform. `invalidate()` calls `lease_->release()` (the components are cleaned up only if this runtime is still the current one; a newer runtime's `attach` already cleaned up after it otherwise). Every call starts with `const auto use = lease_->lockIfCurrent(); if (!use) …`: a shared lock on `AudioClients`' mutex held for the whole call, empty once a newer runtime attached or the lease was released, so after either a call returns `Err("The audio system has been invalidated")` (void calls do nothing, getters return 0); `attach` / `release` take the mutex exclusively, so the cleanup waits for a call in progress. Never attach or release while holding the guard.

**Key steps in `install`**:

1. Get `jsi::Runtime *` from the bridge: `reinterpret_cast<facebook::jsi::Runtime *>(self.bridge.runtime)`
2. Get `CallInvoker` — different paths for old Bridge vs New Architecture:
   ```objc
   #if defined(RCT_NEW_ARCH_ENABLED)
     auto jsCallInvoker = _callInvoker.callInvoker;
   #else
     auto jsCallInvoker = self.bridge.jsCallInvoker;
   #endif
   ```
3. Create `AudioAPIRuntime` with the runtime, the invoker wrapped in `ReactJsThreadInvoker`, and `std::in_place_type<IOSAudioSystem>` (it builds the `AudioEventHandlerRegistry`, which holds JS callbacks as `RuntimeBound` handles, and the system over it)
4. Call its `install()`

**Lazy `AVAudioEngine` invariant**: allocating the `AudioEngine` ObjC object at install does NOT create the underlying `AVAudioEngine`. It is created on demand by `createAudioEngineIfNeeded` (first node attach, engine start, rebuild), so apps that only use session management and notifications never allocate it. Every reader of `self.audioEngine` (the `AVAudioEngine` property) inside `AudioEngine.mm` must either nil-guard or call `createAudioEngineIfNeeded` first, and system-driven restart paths (`restartAudioEngine`) must not resurrect an engine when there is no tracked graph.

**Teardown order on reload**: the module's `invalidate` drops its `AudioAPIRuntime`, whose destructor calls `IOSAudioSystem::invalidate()`, which cleans up `AudioEngine` (nils `sharedInstance`) and `AudioSessionManager` (nils `audioSession`) _before_ the JS runtime destroys its HostObjects. So `-[AudioEngine cleanup]` stops the active recorder through `ActiveRecorderHandle` (before taking `_engineLock`) and the later `~AudioRecorderHostObject` stop finds its recorder already idle. Native recorder/player paths keep `assert`ing on the engine singleton: anything that must run at teardown belongs in `cleanup`, not in a destructor. Not in `destroyAudioEnginePreservingSessionDeactivationState`: it runs with `_engineLock` held and is also the route-change rebuild path.

**New Architecture support** (`getTurboModule`):

```objc
#ifdef RCT_NEW_ARCH_ENABLED
- (std::shared_ptr<facebook::react::TurboModule>)getTurboModule:
    (const facebook::react::ObjCTurboModule::InitParams &)params
{
  return std::make_shared<facebook::react::NativeAudioAPIModuleSpecJSI>(params);
}
#endif
```

This connects the ObjC implementation to the codegen-generated C++ TurboModule spec.

**`methodQueue`**: the module runs on a dedicated serial queue (`com.swmansion.audioapi.MainModuleQueue`), not the main thread.


---

## Android Native Module (`AudioAPIModule.kt` + `AudioAPIModule.cpp`)

Android uses **fbjni HybridObject** — a pattern where a Kotlin class holds a C++ peer via `HybridData`. The Kotlin class handles the Java/Kotlin TurboModule protocol; the C++ peer owns the JSI runtime pointer and call invoker.

### Initialization flow

```
AudioAPIModule.kt (init block)
  ├── System.loadLibrary("react-native-audio-api")        // load .so
  ├── get CallInvokerHolderImpl from reactContext
  ├── get WorkletsModule if worklets enabled
  └── mHybridData = initHybrid(workletsModule, jsContext, callInvokerHolder)
            │
            ▼
      AudioAPIModule.cpp::initHybrid (JNI)
        ├── unwrap jsCallInvoker from holder
        ├── reinterpret_cast<jsi::Runtime *>(jsContext)
        ├── [if worklets] get WorkletsModuleProxy
        └── makeCxxInstance(...)   → creates C++ AudioAPIModule peer
                └── stores: jsiRuntime_, jsInvoker_ (ReactJsThreadInvoker), audioEventHandlerRegistry_
```

```
AudioAPIModule.kt::install()
  ├── initHybrid(jsContext, callInvoker, applicationContext, ArtworkLoader)   // builds AudioAPIRuntime → AndroidAudioSystem → its Kotlin AudioSystem
  └── installNative()   // external fun → JNI call
            │
            ▼
      AudioAPIModule.cpp::installNative()
        └── AudioAPIRuntime::install()   // built in the hybrid's constructor with std::in_place_type<AndroidAudioSystem>
```

**`external fun`**: Kotlin keyword for JNI-implemented methods. These are registered in `AudioAPIModule.cpp::registerNatives()`:

```cpp
void AudioAPIModule::registerNatives() {
  registerHybrid({
    makeNativeMethod("initHybrid",          AudioAPIModule::initHybrid),
    makeNativeMethod("installNative",       AudioAPIModule::installNative),
  });
}
```

`registerNatives()` is called from `android/src/main/cpp/audioapi/android/OnLoad.cpp` at `.so` load time.

**`AudioSystem.broadcastEvent`** (Kotlin `system/AudioSystem.kt`) (static native, registered by `AndroidAudioSystem::registerNatives()` from `OnLoad.cpp`; the Android counterpart of iOS components calling `broadcastEvent` on the registry `IOSAudioSystem` hands them): called from Kotlin only by `AudioEventEmitter.emit` (`system/AudioEventEmitter.kt`) with its runtime's id to fire events into that runtime's JS, through the registry its `AndroidAudioSystem` put in the static `registries_` map (dropped once the module's `invalidate()` → `mHybridData.resetNative()` → `~AudioAPIRuntime` has invalidated it). Takes a Java `Map<String, Object>` and converts it to a typed `AudioEventPayload` in `buildPayloadFromJniMap` (`android/src/main/cpp/audioapi/android/JniEventPayloadParser.cpp`), which switches on the event. An event without a case there falls to `EmptyPayload{}`: the event still reaches JS, but with an empty body. When Kotlin starts sending a new event, add its case, building the same payload type the iOS side dispatches (e.g. `ROUTE_CHANGE` → `StringPayload{.name = "reason", ...}`).

---

## Two-Architecture Paths Summary

|                        | Old Bridge                            | New Architecture (TurboModules/Fabric) |
| ---------------------- | ------------------------------------- | -------------------------------------- |
| iOS CallInvoker source | `self.bridge.jsCallInvoker`           | `_callInvoker.callInvoker`             |
| iOS runtime source     | `self.bridge.runtime` (cast)          | same                                   |
| iOS codegen            | `RCT_EXPORT_MODULE` only              | `+ getTurboModule:` implemented        |
| Android CallInvoker    | `reactContext.jsCallInvokerHolder`    | same                                   |
| Android codegen        | `NativeAudioAPIModuleSpec` base class | same (generated)                       |

The JSI injection itself (`AudioAPIRuntime` over `AudioAPIModuleInstaller`) is identical for both architectures — it only needs the `jsi::Runtime *` and a `JsThreadInvoker` wrapping the `CallInvoker`, which is obtained differently but behaves the same.

---

## Pure C++ TurboModule library (`react-native-audio-worklets`)

Extension packages that expose a **C++-only** TurboModule (no JNI implementation) use a hybrid Android setup:

| Piece                                         | Role                                                                                        |
| --------------------------------------------- | ------------------------------------------------------------------------------------------- |
| `react-native.config.js` `cxxModule*` fields  | Registers `NativeAudioWorkletsModule` in app autolinking (`autolinking_cxxModuleProvider`)  |
| `android/build.gradle` + `com.facebook.react` | Runs Codegen → `react_codegen_rnaudioworklets` (JSI spec headers)                           |
| `AudioWorkletsPackage.kt`                     | Stub `BaseReactPackage` so Gradle autolinking includes the library project                  |
| Root `CMakeLists.txt`                         | Static `react-native-audio-worklets` target; linked into `libappmodules.so` via autolinking |
| `common/cpp/NativeAudioWorkletsModule.h`      | Forwarding header — autolinking includes `<NativeAudioWorkletsModule.h>`                    |

iOS uses `NativeAudioWorkletsModuleProvider.mm` + `codegenConfig.ios.modulesProvider` instead.

RN guide: https://reactnative.dev/docs/the-new-architecture/pure-cxx-modules

---

_Maintenance: see [maintenance.md](maintenance.md)._
