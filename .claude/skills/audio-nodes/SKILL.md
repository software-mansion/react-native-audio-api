---
name: audio-nodes
description: >
  C++ audio node engine of react-native-audio-api: where a new node is wired end to end, how graph
  processing gates inputs and breaks cycles, source output width in channel negotiation, the
  AudioParam per-quantum cache, and scheduled-source state (pause, stop time, ended). Use when
  implementing a new Web Audio API node, changing graph processing, channel negotiation or param
  processing, or changing a scheduled source. Trigger phrases: "add a new node",
  "implement AudioNode", "processNode", "AudioParam", "scheduled source", "channel count",
  "cycle breaker".
---

# Audio nodes

## Adding a node

- Touchpoints (`git grep -lE 'Gain(Node|Options)'`): C++ node, options + parser, HostObject,
  context factory, TS class, `jsi-interfaces.ts`, `types.ts`, `api.ts` / `api.web.ts`, web-core,
  mock, C++ test, audiodocs.
- For a spec node also run `pnpm wpt:build && pnpm wpt:filter <name>` in
  `packages/react-native-audio-api` until clean. The filter is a case-sensitive regex over
  lowercase WPT paths: `gainnode`, not `GainNode`.

## Graph processing

- A consumer skips inputs by `rendersThisQuantum_`, never `isProcessable()`: a conditional node
  demotes itself right after `process`, before its consumers run.
- Cycle breakers (`canBreakCycle()`, today only `DelayNode`): the reader / writer contract is
  documented in `core/utils/graph/GraphObject.h`.
- Negotiation never resizes a source's buffer: the source swaps its own. A mono source derives
  `MonoSourceNodeOptions`. When the width is known late, the HostObject calls
  `setOutputChannelNumber` and `renegotiate()` before scheduling the swap
  (`AudioBufferSourceNodeHostObject::setBuffer`), never `updateChannelCount`.

## AudioParam

- `process*Param` caches its result per (frames, time): pass one `getCurrentTime()` value to every
  param in a `processNode`, and advance the clock between quanta in tests.
- Store scheduled times as given and snap to the frame grid only when deciding an effect.

## Scheduled sources

- `hasEnded` is the only state JS may read across threads; JS wrappers track the transitions they
  request.
- A paused source must still reach `updatePlaybackInfo` every quantum, because its stop time
  still applies: no early return.
- `AudioFileSourceNode` resumes through `start()`, so its override must keep `stopTime_`.
- `MediaElementAudioSourceNode` is a plain pass-through edge: never give it a pointer or side
  channel to the file source; the route lives in JS (`useAudioSourceLoader`).
