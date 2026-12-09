---
name: host-objects
description: >
  Covers how to create, structure, and maintain JSI HostObjects that bridge C++ audio nodes to
  JavaScript in react-native-audio-api. Explains naming conventions, property/method exposure via
  macros, shadow state for JS↔audio-thread communication, JSI argument parsing, return value
  patterns, memory pressure, factory wiring in BaseAudioContextHostObject, and common pitfalls.
  Use this skill when creating a new audio node HostObject, modifying existing HostObject get/set/call
  logic, wiring a new node into the context factory, or debugging JSI-related crashes and type errors.
  Trigger phrases: "add HostObject", "create JSI bridge", "expose C++ node to JS", "shadow state",
  "scheduleAudioEvent from setter", "JSI property getter", "HostObject crashes", "new audio node".
---

# Skill: HostObjects

Scope: C++ JSI HostObject layer — `packages/react-native-audio-api/common/cpp/audioapi/HostObjects/`

HostObjects are the middle layer between the TypeScript API and the C++ audio engine. They expose C++ audio node state and methods to JavaScript via JSI (no bridge serialization), and route state changes to the audio thread via a lock-free SPSC event queue.

Golden references: `GainNodeHostObject.h/.cpp` (effect node), `OscillatorNodeHostObject.h/.cpp` (source node). Mirror their structure for any new HostObject. See [full examples](examples.md) for annotated implementations.

---

## Critical Pitfalls — Read Before Writing Any Code

- **NEVER read from `node_` in a getter** if the property can be written by the audio thread. Use shadow state or atomics instead.
- **NEVER call `node_->someMethod()` directly from a setter** — always schedule via `scheduleAudioEvent`. The audio thread may be mid-render.
- **ALWAYS register getters/setters/functions in the constructor.** Anything not added to `addGetters`/`addSetters`/`addFunctions` is silently missing from JS.
- **Match property names exactly.** The string in `JSI_EXPORT_PROPERTY_GETTER` becomes the JS property name. A typo means the property doesn't exist in JS.
- **Clear callback IDs in the destructor** for any HO that registers audio events. Otherwise the audio thread fires into a destroyed JS function.
- **Call `setExternalMemoryPressure` once per native allocation, on the JS object whose collection frees it**, never again on objects that merely share it (see _External memory pressure_).
- **Use `jsiutils::throwException()`** from `audioapi/jsi/JsiUtils.h` when throwing a named JS error (for example, `InvalidAccessError`) instead of rebuilding the `Error` object in a HostObject.
- **Shadow state must be initialized** from `options` in the constructor — JS may read a property before ever setting it.
- **Typed node pointers are `T *const`.** Mirror `AudioNode *const audioNode_` — declare as `GainNode *const gainNode_;` (const pointer, mutable object), initialize in the ctor initializer list via `typedAudioNode<T>(node_)`. Never use `T *foo_ = nullptr`.

---

## Three-Layer Architecture

Every audio node has three layers. HostObject is the middle one:

```mermaid
flowchart TD
  TS["TypeScript class\n(src/core/)"]
  HO["HostObject\n(C++ — audioapi::HostObject subclass)"]
  AN["AudioNode\n(C++ core — audio thread)"]

  TS <--> |"JSI — direct memory, no serialization"| HO
  HO <--> |"shared_ptr\nscheduleAudioEvent → SPSC"| AN
```

There is **no strong typing** between the C++ HostObject and the TypeScript interface. Alignment is by convention — property names and function signatures must match manually.

---

## Directory Structure

```
HostObjects/
├── AudioNodeHostObject.h/.cpp            # Base for all audio node HOs
├── AudioParamHostObject.h/.cpp           # AudioParam wrapper
├── BaseAudioContextHostObject.h/.cpp     # Factory — all createXxx() methods live here
├── AudioContextHostObject.h/.cpp         # Realtime context (adds close/resume/suspend)
├── OfflineAudioContextHostObject.h/.cpp
├── analysis/
│   └── AnalyserNodeHostObject.h/.cpp
├── destinations/
│   └── AudioDestinationNodeHostObject.h
├── effects/
│   ├── GainNodeHostObject.h/.cpp
│   ├── BiquadFilterNodeHostObject.h/.cpp
│   ├── DelayNodeHostObject.h/.cpp
│   ├── IIRFilterNodeHostObject.h/.cpp
│   ├── StereoPannerNodeHostObject.h/.cpp
│   ├── PannerNodeHostObject.h/.cpp
│   ├── WaveShaperNodeHostObject.h/.cpp
│   ├── ConvolverNodeHostObject.h/.cpp
│   ├── ChannelMergerNodeHostObject.h/.cpp   # Composite: routes inputs to slot hosts
│   ├── ChannelSplitterNodeHostObject.h/.cpp # Composite: routes outputs from slot hosts
│   ├── WorkletNodeHostObject.h/.cpp
│   └── WorkletProcessingNodeHostObject.h/.cpp
├── sources/
│   ├── AudioScheduledSourceNodeHostObject.h/.cpp  # Base for timed sources
│   ├── AudioBufferBaseSourceNodeHostObject.h/.cpp # Base for buffer sources
│   ├── OscillatorNodeHostObject.h/.cpp
│   ├── AudioBufferSourceNodeHostObject.h/.cpp
│   ├── AudioBufferQueueSourceNodeHostObject.h/.cpp
│   ├── ConstantSourceNodeHostObject.h/.cpp
│   ├── AudioBufferHostObject.h/.cpp               # Data container, not a node
│   └── RecorderAdapterNodeHostObject.h/.cpp       # `consumer` getter: its AudioConsumerHostObject
├── inputs/
│   └── AudioRecorderHostObject.h/.cpp
├── events/
│   └── AudioEventHandlerRegistryHostObject.h/.cpp
└── utils/
    ├── JsEnumParser.h/.cpp      # Enum ↔ string conversions
    ├── NodeOptionsParser.h      # Parses JS option objects into C++ structs
    │                            # Use setNumericOption (NumericOption concept) for scalar numbers
    ├── AudioDecoderHostObject.h/.cpp
    ├── AudioDecodeStreamHostObject.h/.cpp  # Owns a serial lane (see below)
    └── AudioFileUtilsHostObject.h/.cpp
```

**A HostObject wrapping an engine object that is not thread-safe owns a lane.** `AudioDecodeStreamHostObject` keeps an open decoder that `read`, `seek` and `close` must never touch concurrently, and whose calls must run in the order JS made them. It owns a `SerialTaskExecutor` and builds its `PromiseVendor` on it (`PromiseVendor(runtime, jsInvoker, lane_)`): every promise body runs on that one worker, in call order, with no lock. A call that returns nothing to JS (`close`) is scheduled on the same lane directly, so it stays ordered with the promises. Build such a HostObject on the JS thread — inside the `PromiseResolver` when it is the result of an async open — because a lane takes a single producer. The engine logic itself lives outside `HostObjects/` (`decoding/AudioDecodeStream`), where the C++ tests can reach it.

**Scheduling on a full lane blocks the JS thread.** `SerialTaskExecutor::schedule` waits when its queue (32 tasks by default) is full, and a HostObject function runs on the JS thread: a burst of unawaited `read` calls would hold it until the decoder caught up. Where JS may call without awaiting, the TypeScript wrapper forwards one operation at a time — `AudioDecodeStream.runInOrder` chains each `read`, `seek` and `close` on the one requested before it — so the lane never holds more than one operation and the burst waits in JS, in order. Keep the chain alive after a rejection (`result.then(() => undefined, () => undefined)`), or one failed read fails every later one.

**A lane outlives what it served unless it is given up.** A `SerialTaskExecutor` keeps its worker thread for as long as it is referenced, and a HostObject lives until the collector reaches it: a closed decode stream kept an idle thread until then. `AudioDecodeStreamHostObject::close` schedules the close behind the operations already requested, then resets its `PromiseVendor` and its lane; `read` / `seek` throw once the vendor is gone. The operations still queued keep what they need to settle (the promise job captures the call invoker and its resolvers, not the vendor). The TypeScript wrapper rejects reads and seeks itself after `close()`, and adds nothing else: no queue of its own, no back pressure, no cancellation — the library gives the lane's ordering, and a caller that wants queued reads dropped on close chains its own promises. Promise functions JS has not collected yet may still hold the vendor for a while.

**A HostObject destructor runs inside the garbage collector, on a thread it does not choose: it must not wait.** Dropping the last reference to a `SerialTaskExecutor` drains its queue and joins its worker, and that last reference is not always the HostObject's — the promise executor function `PromiseVendor` hands to JS captures the executor too, until JS collects it. `AudioDecodeStreamHostObject` therefore builds its lane with `ShutdownPolicy::Detach` (`utils/TaskOffloader.hpp`): its destructor asks the worker to stop and leaves it to run what is queued — never a thread started only to destroy another. The HostObject's own destructor hands the stream to that lane, because closing a decoder tears a codec down. An open decoder is also invisible to the collector unless it is reported: the stream's JS object carries a nominal `setExternalMemoryPressure`, plus the encoded bytes of an in-memory source.

---

## Macro System

All HostObjects use macros defined in `jsi/HostObject.h`. Always use these — never write raw JSI dispatch code.

### Declaration macros (in .h)

```cpp
JSI_PROPERTY_GETTER_DECL(gain)         // jsi::Value gain(jsi::Runtime &runtime)
JSI_PROPERTY_SETTER_DECL(gain)         // void gain(jsi::Runtime &runtime, const jsi::Value &value)
JSI_HOST_FUNCTION_DECL(setValueAtTime) // jsi::Value setValueAtTime(jsi::Runtime &, const jsi::Value &, const jsi::Value *, size_t)
```

### Implementation macros (in .cpp)

```cpp
JSI_PROPERTY_GETTER_IMPL(GainNodeHostObject, gain) { ... }
JSI_PROPERTY_SETTER_IMPL(GainNodeHostObject, gain) { ... }
JSI_HOST_FUNCTION_IMPL(GainNodeHostObject, setValueAtTime) { ... }
```

### Registration macros (in constructor)

```cpp
addGetters(
    JSI_EXPORT_PROPERTY_GETTER(GainNodeHostObject, gain));
addSetters(
    JSI_EXPORT_PROPERTY_SETTER(GainNodeHostObject, fftSize));
addFunctions(
    JSI_EXPORT_FUNCTION(GainNodeHostObject, connect),
    JSI_EXPORT_FUNCTION(GainNodeHostObject, disconnect));
```

**All getters, setters, and functions must be registered in the constructor.** Anything not registered is invisible to JS.

---

## Shadow State

Shadow state is the core pattern for JS↔audio-thread communication (introduced in PR #942).

### The Problem

The audio node's C++ state is read and written on the **audio thread**. JS runs on a different thread. Without shadow state, reading a property from JS would require either a lock (forbidden on the audio thread) or an atomic (only works for primitives).

### The Solution

The HostObject maintains its own **copy** of the node's properties — the shadow state. This copy:

- Is read/written **only by the JS thread**
- Is always in sync with what JS last set
- Is the source of truth for JS reads

When JS sets a property:

1. Update the shadow copy immediately (JS thread)
2. Schedule an event on `CrossThreadEventScheduler` that will apply the change on the audio thread

When JS reads a property:

1. Return the shadow copy — **do not touch the C++ node**

```cpp
// Header — shadow state declared as private member
class OscillatorNodeHostObject : public AudioScheduledSourceNodeHostObject {
 public:
  JSI_PROPERTY_GETTER_DECL(type);
  JSI_PROPERTY_SETTER_DECL(type);
 private:
  OscillatorType type_;  // shadow copy of node_->type_
};

// Getter — returns shadow, never touches audio thread
JSI_PROPERTY_GETTER_IMPL(OscillatorNodeHostObject, type) {
  return jsi::String::createFromUtf8(
      runtime, js_enum_parser::oscillatorTypeToString(type_));
}

// Setter — updates shadow + schedules audio thread update
JSI_PROPERTY_SETTER_IMPL(OscillatorNodeHostObject, type) {
  auto oscillatorNode = std::static_pointer_cast<OscillatorNode>(node_);
  auto type = js_enum_parser::oscillatorTypeFromString(
      value.asString(runtime).utf8(runtime));

  // 1. Update shadow state (JS thread, immediate)
  type_ = type;

  // 2. Schedule audio thread update (lock-free SPSC)
  auto event = [oscillatorNode, type](BaseAudioContext &) {
    oscillatorNode->setType(type);
  };
  context_->scheduleAudioEvent(std::move(event));
}
```

`context_` is the `std::shared_ptr<BaseAudioContext>` that `AudioNodeHostObject` and `AudioParamHostObject` keep. Nodes and params have no `scheduleAudioEvent` of their own: only HostObjects schedule, and they do it on the context.

### When NOT to use shadow state

| Scenario                                      | Pattern                                                    |
| --------------------------------------------- | ---------------------------------------------------------- |
| Primitive, only written by JS                 | Shadow state (standard)                                    |
| Non-primitive, only written by JS             | Store in TS layer, pass to AudioNode when needed           |
| Primitive, can be written by audio thread     | `std::atomic<T>` on the C++ node; read directly via getter |
| Non-primitive, can be written by audio thread | Triple buffer pattern (see `AnalyserNode` for reference)   |

### AudioParam is a special case

`AudioParam::value_` is `std::atomic<float>` because it can be updated by the audio thread during automation. The HO reads it directly:

```cpp
JSI_PROPERTY_GETTER_IMPL(AudioParamHostObject, value) {
  return {param_->getValue()};  // atomic read, no shadow needed
}

JSI_PROPERTY_SETTER_IMPL(AudioParamHostObject, value) {
  auto event = [param = param_, v = static_cast<float>(value.getNumber())](BaseAudioContext &) {
    param->setValue(v);
  };
  context_->scheduleAudioEvent(std::move(event));
}
```

### Shadow state must be initialized in the constructor

Initialize shadow members from `options` in the constructor — JS may read a property before ever setting it:

```cpp
OscillatorNodeHostObject::OscillatorNodeHostObject(...) {
  type_ = options.type;  // Initialize shadow from options
}
```

---

## Argument Parsing

### Primitives

```cpp
float v       = static_cast<float>(args[0].asNumber());
double d      = args[0].asNumber();
int i         = static_cast<int>(args[0].asNumber());
bool b        = args[0].asBool();
std::string s = args[0].asString(runtime).utf8(runtime);
```

`asX()` throws on a wrong type, but not always the same exception: `asNumber()` / `asBool()` throw `jsi::JSINativeException`, `asString()` / `asObject()` throw `jsi::JSError`. A C++ `catch (const jsi::JSError &)` therefore misses the first two; JS sees an `Error` either way. `getX()` only `assert`s, so in release a wrong type reads garbage (and `getHostObject<T>` on the wrong object is undefined behaviour, while `asHostObject<T>` throws). Use `getX()` only right after an `isX()` check on the same value. Don't add `isX()` + `JSError` guards in front of `asX()`. Most existing HostObjects still use `getX()`.

### Optional arguments — check count first

`args` holds exactly `count` values; reading `args[count]` is out of bounds, and `asX()` cannot catch it.

```cpp
// args[2] is optional, default -1
double duration = (count > 2 && !args[2].isUndefined()) ? args[2].asNumber() : -1.0;
```

An optional string argument follows the same pattern: `count > i && args[i].isString() ? args[i].getString(runtime).utf8(runtime) : fallback`. A required one is `args[i].asString(runtime).utf8(runtime)`, which throws a JS `Error` on a non-string. For optional properties of an options object, use `jsiutils::optionalString` / `optionalBool` (`jsi/JsiUtils.h`), which return `std::nullopt` when the property is missing or of another type.

### TypedArrays (Float32Array, Uint8Array, etc.)

Read a typed-array argument with `jsiutils::typedArrayElements<T>` (`jsi/JsiUtils.h`). It returns
a `std::span<T>` over exactly the elements the view covers:

```cpp
JSI_HOST_FUNCTION_IMPL(AnalyserNodeHostObject, getByteFrequencyData) {
  auto data = jsiutils::typedArrayElements<uint8_t>(runtime, args[0]);
  analyserNode_->getByteFrequencyData(data.data(), static_cast<int>(data.size()));
  return jsi::Value::undefined();
}
```

Never read `.buffer` and use `arrayBuffer.data()` / `size()` directly: the buffer can be shared
with other views, so a `subarray()` (non-zero `byteOffset`, shorter `byteLength`) would read or
write the wrong elements. Use `const T` for inputs. The span points into JS memory — copy it
before handing it to another thread.

### HostObject arguments (node-to-node)

```cpp
JSI_HOST_FUNCTION_IMPL(AudioNodeHostObject, connect) {
  auto obj = args[0].getObject(runtime);
  if (obj.isHostObject<AudioNodeHostObject>(runtime)) {
    auto other = obj.getHostObject<AudioNodeHostObject>(runtime);
    node_->connect(other->node_);
  } else if (obj.isHostObject<AudioParamHostObject>(runtime)) {
    auto param = obj.getHostObject<AudioParamHostObject>(runtime);
    node_->connect(param->param_);
  }
  return jsi::Value::undefined();
}
```

`connect` / `disconnect` trust their destination argument: the TS `AudioNode` rejects a destination from another context (`this.context !== destination.context`, `InvalidAccessError`) before it unwraps `destination.node`, and that comparison is also what stops a non-node value from reaching `getObject`, which asserts on a non-object. Keep such checks in TS for any new method that takes a node or param; the HostObject does not repeat them.

### Extracting a HostObject's inner C++ object

```cpp
auto periodicWave = args[0]
    .getObject(runtime)
    .getHostObject<PeriodicWaveHostObject>(runtime);
oscillatorNode->setPeriodicWave(periodicWave->periodicWave_);
```

---

## Return Value Patterns

### Primitives

```cpp
return {fftSize_};                                          // int/float/double
return {true};                                              // bool
return jsi::String::createFromUtf8(runtime, "suspended");  // string
return jsi::Value::undefined();                             // void
return jsi::Value::null();                                  // null
```

### A HostObject

```cpp
JSI_PROPERTY_GETTER_IMPL(GainNodeHostObject, gain) {
  auto gainNode  = std::static_pointer_cast<GainNode>(node_);
  auto gainParam = std::make_shared<AudioParamHostObject>(gainNode->getGainParam());
  return jsi::Object::createFromHostObject(runtime, gainParam);
}
```

### A plain JS object

```cpp
auto result = jsi::Object(runtime);
result.setProperty(runtime, "status", jsi::String::createFromUtf8(runtime, "success"));
result.setProperty(runtime, "path",   jsi::String::createFromUtf8(runtime, path));
return result;
```

### A Float32Array wrapping native memory

```cpp
JSI_HOST_FUNCTION_IMPL(AudioBufferHostObject, getChannelData) {
  auto audioArrayBuffer = sharedBuffer_->exposeChannel(static_cast<size_t>(args[0].getNumber()));
  auto arrayBuffer      = jsi::ArrayBuffer(runtime, audioArrayBuffer);

  auto float32ArrayCtor = runtime.global()
      .getPropertyAsFunction(runtime, "Float32Array");
  auto float32Array = float32ArrayCtor
      .callAsConstructor(runtime, arrayBuffer)
      .getObject(runtime);

  return float32Array;
}
```

The view aliases native memory for as long as JS keeps it, and the `shared_ptr` inside the `jsi::ArrayBuffer` keeps that memory alive on its own. When the native side later needs the view to stop aliasing (Web Audio's "acquire the content" on `AudioBufferSourceNode.start()`), it must retain the returned storage and replace it afterwards, so the old view keeps the old storage and stops reaching the buffer.

That bookkeeping — copy-on-write against playing nodes, tracking exposed views, the spec's `copyFromChannel` / `copyToChannel` range rules — lives in the engine class `core/sources/SharedAudioBuffer`, not in `AudioBufferHostObject`. An AudioBuffer involves no inter-thread events (every member runs on the JS thread), so nothing forces its logic into the host layer; the host object only unpacks JSI arguments and wraps the returned storage. `SharedAudioBuffer` is unit-tested in `test/src/core/sources/SharedAudioBufferTest.cpp`, which the HostObject layer cannot be (see `build-compilation-dependencies`). Its per-channel flag vectors are sized in the constructor: sizing them lazily on first share crashed the view cut-off the moment the order of the two steps flipped.

`AudioBufferSourceNodeHostObject` holds the assigned `AudioBufferHostObject` and hands samples to the audio thread in exactly one place, `acquireBufferContent`, which runs on `start()` and on a `setBuffer()` made after start. A `setBuffer()` before start only records the buffer and publishes its channel count; the node reads nothing until acquire, so every JS write made in between is played and nothing has to track content versions. `SharedAudioBuffer::acquireContent` both cuts off the live views and returns the storage-sharing buffer the node plays.

`AudioBufferQueueSourceNodeHostObject::enqueueBuffer` reuses the same mechanism: a buffer of the queue's width is shared through `SharedAudioBuffer::acquireContent` instead of copied, only a buffer of another width is mixed into a private copy, and the TS wrapper calls `invalidateChannelDataCache` after every enqueue. The stretcher is configured inline on the JS thread by the host base `initStretch`, once per node and with no audio event: the audio thread touches it only once the node has content, and the first content is always scheduled behind that call. Audio events are `FatFunction<72, …>`; a handle, a node pointer, two `shared_ptr`s and one scalar already fill the slot, so derive what you can on the audio thread (the queue event reads the width off its content) instead of capturing it.

`AudioEncoderHostObject::encode` (`encodeAudioData`) is the off-thread reader of the same kind: it calls `acquireContent` on every input buffer on the JS thread before `createAsyncPromise`, so the worker reads a snapshot no JS write can race, and `src/core/AudioEncoder.ts` calls `invalidateChannelDataCache` right after the native call. Any new API that reads an `AudioBuffer` off the JS thread follows this pair rather than deep-copying or capturing `getSamples()`.

### External memory pressure

`setExternalMemoryPressure(amount)` attaches `amount` to that one JS object. Hermes keeps a single global total; the amount leaves it only when _that_ object is collected. It never looks at what an object references and never prioritizes big objects: the total only moves the next collection earlier, and a collection removes everything unreachable in the generation it covers. Report memory on the JS object **whose collection frees it**, and report each byte **once**:

- **Samples are reported by the AudioBuffer's JS object only.** Every AudioBuffer reaches JS through `AudioBufferHostObject::createJsObject` (`createAudioBuffer`, decoding, offline rendering, recorder `onAudioReady`). Nodes keep the TS `AudioBuffer` in `_buffer`, which keeps the credited object reachable, so the samples stay counted for as long as any node or user reference exists.
- **Never credit a shared buffer per node.** It was `size × nodes`: on Android, about 210 unstarted source nodes on one 22 MB buffer hit Hermes' `Max heap size was exceeded` at `external ≈ 4.6 GB` and crashed with SIGSEGV in `mqt_v_js`, the #1285 signature. On iOS it never aborted, but ran about one full GC per node (2000 created-and-dropped nodes: 2120 GCs instead of 55). A credit on a young object also shrinks the young generation, so a large credit per newly created node forces a young-generation collection almost every time a node is created.
- **Storage left behind is deliberately unreported.** `detachSharedChannel` gives the _buffer_ the fresh copy, so a JS write or `getChannelData` on a channel nodes are playing leaves the old storage to those nodes, and `acquireContent` leaves a cut-off view its old storage. Nobody reports that copy: writing into a buffer after `start()` is rare, and under-reporting only delays a collection, whereas over-reporting aborts the runtime. (Handing the old storage to the holders' JS objects via `jsi::WeakObject`s was implemented and then removed as not worth the bookkeeping.) So `getChannelData` views report nothing, and a node's own credit (`getMemoryPressure()`) covers only its own state.

Verify with `HermesInternal.getInstrumentedStats().js_externalBytes` around `gc()` (both exist in debug builds) through `debugger-evaluate`.

---

## Enum Parsing

Use `JsEnumParser` (`utils/JsEnumParser.h`) for all enum ↔ string conversions. Never hardcode strings.

```cpp
// String → enum
auto type = js_enum_parser::oscillatorTypeFromString(
    value.asString(runtime).utf8(runtime));

// Enum → string
return jsi::String::createFromUtf8(
    runtime, js_enum_parser::oscillatorTypeToString(type_));
```

When adding a new enum, add both directions to `JsEnumParser`.

---

## Destructor: Clearing Callbacks

When a HostObject is garbage collected, registered audio callbacks must be cleared. Otherwise the audio thread fires into a destroyed JS function.

```cpp
AudioScheduledSourceNodeHostObject::~AudioScheduledSourceNodeHostObject() {
  auto node = std::static_pointer_cast<AudioScheduledSourceNode>(node_);
  node->setOnEndedCallbackId(0);  // 0 = no listener
}
```

Apply this for every `std::atomic<uint64_t>` callback ID on the node.

---

## TypeScript Counterpart

Each HO must have a matching TS interface and class in `packages/react-native-audio-api/src/core/`.

```ts
// Interface — mirrors C++ HO properties exactly (src/core/interfaces/)
export interface IGainNode extends IAudioNode {
  readonly gain: IAudioParam;
}

// TS class — wraps the C++ HO (src/core/)
class GainNode extends AudioNode {
  readonly gain: AudioParam;

  constructor(context: BaseAudioContext, options?: TGainOptions) {
    // context.context is the C++ BaseAudioContextHostObject
    const gainNode: IGainNode = context.context.createGain(options ?? {});
    super(context, gainNode);
    this.gain = new AudioParam(gainNode.gain, context);
  }
}
```

See the `turbo-modules` skill for full TS wiring details.

---

## Adding to BaseAudioContextHostObject

Every new node needs a factory method. Three steps:

### 1. Declare in `BaseAudioContextHostObject.h`

```cpp
JSI_HOST_FUNCTION_DECL(createMyNode);
```

### 2. Register in `BaseAudioContextHostObject` constructor

```cpp
addFunctions(
    // ... existing entries
    JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createMyNode));
```

### 3. Implement in `BaseAudioContextHostObject.cpp`

```cpp
JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createMyNode) {
  MyNodeOptions options = NodeOptionsParser::parseMyNodeOptions(runtime, args, count);
  auto myNode = std::make_shared<MyNodeHostObject>(context_, options);
  return jsi::Object::createFromHostObject(runtime, myNode);
}
```

Also add `createMyNode()` to the C++ `BaseAudioContext` factory — see the `audio-nodes` skill.

---

---

_Maintenance: see [maintenance.md](maintenance.md)._
