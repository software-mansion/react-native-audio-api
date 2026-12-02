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

  subgraph ios["iOS — AudioAPIModule.mm → AudioAPIHost.mm"]
    B["get jsi::Runtime* · CallInvoker\n[AudioAPIHost initWithJsInvoker:] · installIntoRuntime:"]
  end

  subgraph android["Android — AudioAPIModule.kt + .cpp → AudioAPIHost.cpp"]
    C["AudioSystem.initialize()\nJNI installNative → AudioAPIHost::install"]
  end

  D["AudioAPIModuleInstaller::injectJSIBindings\n(runtime, jsInvoker, eventRegistry, uiRuntime?)"]

  subgraph globals["globalThis — set by injectJSIBindings"]
    G["__createAudioContext\n__createOfflineAudioContext\n__createAudioRecorder\n__createAudioReadyConsumer\n__createAudioBuffer\n__createAudioDecoder\n__createAudioFileUtils\n__isRecordingOngoing\n__consumeLastRecordingResult\n__AudioEventEmitter HostObject"]
  end

  A --> ios
  A --> android
  ios --> D
  android --> D
  D --> globals
```

After `install()` returns, TypeScript code can call `globalThis.__createAudioContext(sampleRate)` and get back a HostObject — no serialization, no bridge round-trip.

---

## TurboModule Spec (`src/react-native/specs/NativeAudioAPIModule.ts`)

Defines the TypeScript interface for the native module. Codegen (React Native's codegen) generates the native binding glue from this file.

```ts
interface Spec extends TurboModule {
  install(): boolean;                           // synchronous — MUST run first
  getDevicePreferredSampleRate(): number;       // synchronous
  setAudioSessionActivity(enabled: boolean): Promise<boolean>;
  setSystemOptions(...): void;
  observeAudioInterruptions(focusType, enabled): void;
  requestRecordingPermissions(): Promise<PermissionStatus>;
  // ... audio devices, notifications ...
}

const NativeAudioAPIModule = TurboModuleRegistry.get<Spec>('AudioAPIModule')!;
```

**`install()` is synchronous** (`RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD` on iOS, `override fun install(): Boolean` on Android). It must complete before the app tries to use any audio API. It is called once, by `registerAudioAPIModule` (below), unless the JSI globals already exist.

### JS side: `AudioAPIModule` (`src/module/`)

NitroUI's implementation lives in `packages/nitro-audio-api/src/NitroAudioAPIModule.ts`: its `native` adapts the Nitro `AudioSystem` HybridObject (whose spec mirrors `AudioAPINativeModule`) and `AudioAPIInstaller`. A new method on the TurboModule spec needs the same method on `AudioSystem.nitro.ts` and both its implementations (`apple/HybridAudioSystem.mm`, `android/.../HybridAudioSystem.kt`).

The TS core never imports `react-native` or the spec. It reaches the host through `audioAPIModule()`, which returns the registered `AudioAPIModule` (`AudioAPIModule.ts`):

- `native`: the native module's methods (`AudioAPINativeModule`). React Native's spec must stay assignable to it, so a spec change that is not mirrored there fails `tsc` in `src/react-native/registerModule.ts`.
- `resolveAssetUri(asset)`: the URI of a bundled asset (React Native: `Image.resolveAssetSource`).
- `isBundledAsset(path)`: whether a path names an asset only `native.readAndroidReleaseAssetBytesAsBase64` can read (React Native: Android release builds).

`registerAudioAPIModule(module)` stores it and installs the JSI bindings. Each framework's entry calls it first: `src/api.ts` imports `./react-native/registerModule` before re-exporting `./core-api` (every host-independent export) and the React Native-only `<Audio>` component. Nothing reachable from `core-api.ts` may import `react-native`. `react-native/Audio/` is React Native UI and keeps using the spec directly; it also ships on web, where the spec's `.web.ts` mock stands in. A test that imports core modules without an entry registers a stub (`tests/audio-context-options.test.ts`).

**Web mock** (`src/react-native/specs/NativeAudioAPIModule.web.ts`): on the web platform, the whole spec is mocked with no-ops and resolved promises (e.g. permissions always return `'Granted'`). This file replaces the native spec at bundle time for web builds.

---

## `AudioAPIModuleInstaller` (`common/cpp/audioapi/AudioAPIModuleInstaller.h`)

The single C++ class that owns JSI injection. It is `#include`-d by both iOS (`.mm`) and Android (`.cpp`) native modules, keeping the injection logic platform-agnostic.

```cpp
class AudioAPIModuleInstaller {
 public:
  static void injectJSIBindings(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<IJsThreadInvoker> &jsInvoker,
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry);
};
```

Shared C++ never sees React Native's `CallInvoker`: it takes `IJsThreadInvoker` (`jsi/IJsThreadInvoker.h`, one method, `invokeAsync`). Each host wraps its own invoker once and passes the same object to the registry and the installer: React Native with `ReactJsThreadInvoker` (`react-native/ReactJsThreadInvoker.h`), the WPT harness with `SyncCallInvoker`, nitro-ui with an adapter over Nitro's `Dispatcher` (hold it by `weak_ptr`, as Nitro's own `Callback` does). Every invoker must stay callable after its runtime is torn down and drop the work: registries, promises and audio-thread callbacks call it past teardown.

Each `get*Function()` private method creates a `jsi::Function` via `jsi::Function::createFromHostFunction()`. The lambda captures the dependencies it needs (`jsInvoker`, `audioEventHandlerRegistry`) by value (shared_ptr). The header is header-only; there is no `.cpp`.

`RN_AUDIO_API_ENABLE_WORKLETS` is gone. `__createAudioContext` takes sample rate, an optional latency-hint string, and an optional Android output-profile string. It does not take a worklet runtime.

**Global names** start with `__` (declared in `src/module/globals.d.ts`): they are internal, read only by the TS wrappers, and the prefix keeps them clear of top-level TS names, which a scope-hoisting bundler (NitroUI's) would turn into globals that replace them. `check:host-independence` fails on such a collision.

**Adding a new top-level global**: add a `static jsi::Function getCreateXxxFunction(...)` private method and a `setProperty("__createXxx", ...)` call in `injectJSIBindings`, then declare it in `globals.d.ts`. This is only needed for objects that JS creates directly (not objects created as properties of another HostObject).

**Construction-time options** (e.g. `new AudioRecorder({ androidInputPreset, iosVoiceProcessing })`) travel as positional args of these factory functions — there is no options object and no TurboModule method involved. Three rules:

- Parse defensively — `if (count > N && args[N].isBool())` — and keep the no-arg behavior as the default, so an older JS bundle against a newer binary still works.
- Update `src/module/globals.d.ts` in the same change; it is the only type contract for these globals.
- Platform-specific options are passed to _both_ platforms and consumed by the `#ifdef ANDROID` branch in the HostObject constructor; the other platform ignores its counterpart. Name them with the platform prefix (`androidInputPreset`, `iosVoiceProcessing`) so the asymmetry is visible from JS.

---

## Host-independent bootstrap (`AudioAPIHost`)

`check:host-independence` (in `check`) enforces the split below on every layer (see post-work-checks). Each platform splits its bootstrap in two: an `AudioAPIHost` that imports nothing from React Native, and React Native's `AudioAPIModule`, a thin adapter in a `react-native/` folder (Kotlin: the root package) that unwraps the runtime and `CallInvoker`, wraps it in `ReactJsThreadInvoker`, and hands both to the host. Another host (nitro-ui) does the same with its own invoker. Keep new system state in the host or the managers it owns, never on the module.

The platform system code under the host imports nothing from React Native either; whatever needs React stays in the adapter:

- **iOS**: async `AudioSessionManager` calls take `AudioAPIResolveBlock` / `AudioAPIRejectBlock`, declared with the same signatures as React's promise blocks, so the module passes `resolve` / `reject` straight through.
- **Android** (`com.swmansion.audioapi.system.**` is React-free; the RN adapter is the root package):
  - `AudioSystem` and everything it builds (`ForegroundServiceManager`, `NativeFileInfo`, ...) take a plain `Context` and keep its application context.
  - Notification options arrive as `NotificationOptions` (`Map<String, Any?>`; the module passes `ReadableMap.toHashMap()`), read through accessors named like `ReadableMap`'s.
  - Results are plain maps; the module converts them with `Arguments.makeNativeMap`.
  - Permissions need the host's current activity and result callback, so `AudioPermissions` / `PermissionRequestListener` live in the root package and the module builds them; the status checks every host shares (`PermissionStatus.ofRecording` / `ofNotifications`, given the host's current activity) and the `PermissionStatus` enum stay in `system/`.
  - Playback artwork loads through the `ArtworkLoader` interface handed to `AudioSystem.initialize`; React Native's is `FrescoArtworkLoader` (shares the app's Fresco pipeline, delivers on the NativeModules queue the notification methods run on). Bundled drawables reach it as `res:/<id>`.

## iOS Native Module (`AudioAPIModule.mm` + `AudioAPIHost.mm`)

`AudioAPIHost` (`ios/audioapi/ios/AudioAPIHost.h`) owns the `AudioEngine`, `AudioSessionManager`, `SystemNotificationManager`, `NotificationRegistry` and the event registry. `initWithJsInvoker:` creates them, `installIntoRuntime:` calls the installer, `dispatchEvent:payload:` sends a system event to JS (any thread, dropped after `cleanup`), `cleanup` tears them down. The managers get the host (weak) through `initWithAudioAPIHost:` and reach the engine, session and event dispatch through it.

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
3. `self.host = [[AudioAPIHost alloc] initWithJsInvoker:make_shared<ReactJsThreadInvoker>(jsCallInvoker)]`, then `[self.host installIntoRuntime:*jsiRuntime]`

Every other module method forwards to `self.host.<manager>`; `invalidate` calls `[self.host cleanup]`.

**Lazy `AVAudioEngine` invariant**: allocating the `AudioEngine` ObjC object at install does NOT create the underlying `AVAudioEngine`. It is created on demand by `createAudioEngineIfNeeded` (first node attach, engine start, rebuild), so apps that only use session management and notifications never allocate it. Every reader of `self.audioEngine` inside `AudioEngine.mm` must either nil-guard or call `createAudioEngineIfNeeded` first, and system-driven restart paths (`restartAudioEngine`) must not resurrect an engine when there is no tracked graph.

**Teardown order on reload**: `invalidate` cleans up `AudioEngine` (nils `sharedInstance`) and `AudioSessionManager` (nils `audioSession`) _before_ the JS runtime destroys its HostObjects. So `-[AudioEngine cleanup]` stops the active recorder through `ActiveRecorderHandle` (before taking `_engineLock`) and the later `~AudioRecorderHostObject` stop finds its recorder already idle. Native recorder/player paths keep `assert`ing on the engine singleton: anything that must run at teardown belongs in `cleanup`, not in a destructor. Not in `destroyAudioEnginePreservingSessionDeactivationState`: it runs with `_engineLock` held and is also the route-change rebuild path.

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

**`-[AudioAPIHost dispatchEvent:payload:]`**: called from Objective-C system callbacks (audio session interruption, volume change, notification actions) with a typed `AudioEventPayload`; it broadcasts to every JS listener of the event.

---

## Android Native Module (`AudioAPIModule.kt` + `AudioAPIModule.cpp` + `AudioAPIHost.cpp`)

The Kotlin system integration (`AudioSystem` and the components it builds) is process-wide, so the C++ host is too: `AudioAPIHost` (`android/src/main/cpp/audioapi/android/AudioAPIHost.h`) has static `install(runtime, jsInvoker)` and `dispatchEvent(event, payload)`. The latest `install` owns the event registry (a reload replaces the previous runtime's). There is no uninstall: until the next install the old registry may still dispatch, which is safe because its handlers are `RuntimeBound` (released with the runtime) and every `IJsThreadInvoker` must stay callable after teardown and drop the work. One registry per process means only the latest installed runtime gets system events. It is behind a leaf mutex; `dispatchEvent` copies the registry out and dispatches unlocked. `install` also warms `NativeFileInfo`'s cache on the attached thread.

The React Native adapter is a static-JNI `jni::JavaClass` (no `HybridData`):

```
AudioAPIModule.kt::install()
  ├── AudioSystem.initialize(applicationContext, ArtworkLoader(reactContext))   // also NativeFileInfo.initialize
  └── installNative(jsContext, callInvokerHolder)      // external fun → JNI
            │
            ▼
      AudioAPIModule.cpp::installNative
        └── AudioAPIHost::install(*runtime, make_shared<ReactJsThreadInvoker>(callInvoker))
                └── AudioAPIModuleInstaller::injectJSIBindings(...)
```

Natives are registered from `android/src/main/cpp/audioapi/android/react-native/OnLoad.cpp` at `.so` load time (`AudioAPIModule`, `NativeAudioEvents`, `NativeRecorderControl`, `NativeInputRouting`).

**Kotlin → JS events: `AudioEventEmitter.emit(event, body)`** (`system/AudioEventEmitter.kt`), the one sender every Kotlin component is handed; it calls the static-JNI `NativeAudioEvents.dispatch` (`system/NativeAudioEvents.kt` + `android/src/main/cpp/audioapi/android/system/NativeAudioEvents.cpp`), so no sender holds the module. The native side converts the `Map<String, Any>` body to a typed `AudioEventPayload` in `buildPayloadFromJniMap` (`android/src/main/cpp/audioapi/android/JniEventPayloadParser.cpp`), which switches on the event, and forwards to `AudioAPIHost::dispatchEvent`. An event without a case there falls to `EmptyPayload{}`: the event still reaches JS, but with an empty body. When Kotlin starts sending a new event, add its case, building the same payload type the iOS side dispatches (e.g. `ROUTE_CHANGE` → `StringPayload{.name = "reason", ...}`).

---

## Two-Architecture Paths Summary

|                        | Old Bridge                            | New Architecture (TurboModules/Fabric) |
| ---------------------- | ------------------------------------- | -------------------------------------- |
| iOS CallInvoker source | `self.bridge.jsCallInvoker`           | `_callInvoker.callInvoker`             |
| iOS runtime source     | `self.bridge.runtime` (cast)          | same                                   |
| iOS codegen            | `RCT_EXPORT_MODULE` only              | `+ getTurboModule:` implemented        |
| Android CallInvoker    | `reactContext.jsCallInvokerHolder`    | same                                   |
| Android codegen        | `NativeAudioAPIModuleSpec` base class | same (generated)                       |

The JSI injection itself (`AudioAPIModuleInstaller`) is identical for both architectures — it only needs the `jsi::Runtime *` and an `IJsThreadInvoker` wrapping the `CallInvoker`, which is obtained differently but behaves the same.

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
