---
name: host-objects
description: >
  JSI HostObjects that expose C++ audio nodes and engine objects to JavaScript in
  react-native-audio-api: property/method macros, shadow state for JS↔audio-thread state, option
  parsing, external memory pressure, factory wiring in BaseAudioContextHostObject, lifetime and
  destructor rules. Use when creating or changing a HostObject, wiring a node into the context
  factory, or debugging JSI crashes and type errors. Trigger phrases: "add HostObject",
  "create JSI bridge", "expose C++ node to JS", "shadow state", "scheduleAudioEvent from setter",
  "JSI property getter", "HostObject crashes", "new audio node", "external memory".
---

# HostObjects

Golden reference: `HostObjects/effects/GainNodeHostObject.h` + `.cpp`, created in
`HostObjects/BaseAudioContextHostObject.cpp` (`createGain`) with options parsed by
`HostObjects/utils/NodeOptionsParser.h`. Mirror that shape.

## Where a property's state lives

| Property | Store it |
| --- | --- |
| Primitive, never written by the audio thread | shadow copy in the HostObject; setter updates it, then `scheduleAudioEvent` |
| Non-primitive, never written by the audio thread | in the TS class, copied to the node |
| Primitive, written by the audio thread | `std::atomic` on the node |
| Struct written by the audio thread | `utils/TripleBuffer.hpp` |

Never read `node_` in a getter when the audio thread can write that property.

## Rules

- Throw named JS errors through `jsiutils::throwException` (`jsi/JsiUtils.h`).
- A HostObject that wraps a non-thread-safe engine object owns a `SerialTaskExecutor` lane, built
  on the JS thread (single producer). Engine logic stays outside `HostObjects/`.
- The destructor runs inside GC and must not wait: use `ShutdownPolicy::Detach` and hand teardown
  to the lane. Release JS callbacks there (see `thread-safety-itc`).
- Parse factory arguments defensively and keep a no-argument default, so an old JS bundle still
  runs on a new binary.

## External memory (Hermes)

- Call `setExternalMemoryPressure` once per allocation, on the object whose collection frees it.
  Samples are credited by the `AudioBuffer` JS object only, never per node: per-node credit
  over-reported and OOM'd Hermes at ~210 nodes (#1285).
- The credit sticks to one object and the total only moves at the next GC. Verify with
  `HermesInternal.getInstrumentedStats().js_externalBytes` around `gc()`.

## AudioBuffer sharing

- Copy-on-write and view tracking live in `core/sources/SharedAudioBuffer.h`, with no
  inter-thread events, so C++ tests reach them.
- A view aliases native memory: acquiring must retain and replace the storage so old views stop
  reaching the buffer.
- `AudioBufferSourceNode` hands samples to the audio thread only in `acquireBufferContent`
  (start, or `setBuffer` after start).
