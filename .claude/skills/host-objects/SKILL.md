---
name: host-objects
description: >
  JSI HostObjects that expose C++ audio nodes and engine objects to JavaScript in
  react-native-audio-api: where a property's state lives (shadow state, atomics, TripleBuffer),
  named JS errors, task lanes and destructor rules, external memory pressure, AudioBuffer sharing.
  Use when creating or changing a HostObject, wiring a node into the context factory, or debugging
  HostObject lifetime crashes. Trigger phrases: "add HostObject", "create JSI bridge",
  "expose C++ node to JS", "shadow state", "JSI property getter", "HostObject crashes",
  "external memory".
---

# HostObjects

Node HostObjects are created in `HostObjects/BaseAudioContextHostObject.cpp` (`createGain`) from
options parsed by `HostObjects/utils/NodeOptionsParser.h`.

## Where a property's state lives

| Property | Store it |
| --- | --- |
| Primitive, never written by the audio thread | shadow copy in the HostObject; setter updates it, then `scheduleAudioEvent` |
| Non-primitive, never written by the audio thread | in the TS class, copied to the node |
| Primitive, written by the audio thread | `std::atomic` on the node |
| Struct written by the audio thread | `utils/TripleBuffer.hpp` |

A getter never reads plain (non-atomic) node state.

## Rules

- Throw named JS errors through `jsiutils::throwException` (`jsi/JsiUtils.h`).
- A HostObject that wraps a non-thread-safe engine object owns a `SerialTaskExecutor` lane, built
  on the JS thread (single producer). Engine logic stays outside `HostObjects/`.
- The destructor runs inside GC and must not wait: use `ShutdownPolicy::Detach` and hand teardown
  to the lane. JS callbacks are the exception: release them in the destructor itself
  (`thread-safety-itc`).
- `AudioBuffer` copy-on-write and view tracking live in `core/sources/SharedAudioBuffer.h`, with
  no inter-thread events, so C++ tests reach them.

## External memory (Hermes)

- Call `setExternalMemoryPressure` once per allocation, on the object whose collection frees it.
  Samples are credited by the `AudioBuffer` JS object only, never per node: per-node credit
  over-reports until Hermes OOMs.
- Verify with `HermesInternal.getInstrumentedStats().js_externalBytes` around `gc()`; the total
  only moves at a GC.
