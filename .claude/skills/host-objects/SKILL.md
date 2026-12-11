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

## Where a property's state lives

| Property | Store it |
| --- | --- |
| Primitive, never written by the audio thread | shadow copy in the HostObject; setter updates it, then `scheduleAudioEvent` |
| Non-primitive, never written by the audio thread | in the TS class, copied to the node |
| Primitive, written by the audio thread | `std::atomic` on the node |
| Struct written by the audio thread | `utils/concurrency/TripleBuffer.hpp` |

A getter never reads plain (non-atomic) node state.

## Rules

- A HostObject that wraps a non-thread-safe engine object owns a `SerialTaskExecutor` lane, built
  on the JS thread (single producer). Engine logic stays outside `jsi/`.
- The destructor runs inside GC and must not wait: use `ShutdownPolicy::Detach` and hand teardown
  to the lane. Detach skips only the join: scheduling teardown and the shutdown marker still wait
  while the lane's queue (`WAIT_ON_FULL`) is full, so never let a GC-owned lane fill.
- Code that reads an `AudioBuffer` off the JS thread calls `acquireContent` on the JS thread
  first (`AudioEncoderHostObject::encode`).
- Read arguments with `asX()`, not `getX()`, which only asserts; most existing HostObjects still
  use `getX()`, so don't copy them.
- The C++ test binary does not compile node HostObjects: build them with
  `pnpm --filter react-native-audio-api node:build` (the WPT addon).

## External memory (Hermes)

- Credit each allocation once, on the object whose collection frees it: `jsiutils::createHostObject`
  for a new object, `setExternalMemoryPressure` directly only to change a live object's credit.
  Shared `AudioBuffer` samples are credited by the `AudioBuffer` JS object only, never again by
  each node using them: double credit over-reports until Hermes OOMs. A node's own copies and DSP
  state are credited on the node (`ConvolverNodeHostObject`).
- Verify with `HermesInternal.getInstrumentedStats().js_externalBytes` around `gc()`; the total
  only moves at a GC.
