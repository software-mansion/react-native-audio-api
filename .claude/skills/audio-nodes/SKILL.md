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
- Negotiation never resizes a source's buffer: the source swaps its own. When the width is known late, the HostObject calls
  `setOutputChannelNumber` and `renegotiate()` before scheduling the swap
  (`AudioBufferSourceNodeHostObject::setBuffer`), never `updateChannelCount`.

## Lifetime

- An audio-thread setter never assigns over a heap-owning member: JS may have dropped the old
  value, so hand it to the disposer (`disposer.dispose(std::exchange(member_, ...))`, see
  `OscillatorNode::replacePeriodicWave`). Only byte-copyable types survive the disposer: no
  `std::list`.
- A finished source hands what it no longer needs to `RenderQuantum::disposer` from the render
  that finished it (`processNode` / `advanceWithoutRender`; `disable()` has no disposer): the
  node lives until JS collects its HostObject. Every later use of a released member checks for
  null, and what JS reads from it is copied at construction (`isLive_`).

## AudioParam

- A test that re-processes a node hands it a later `RenderQuantum` (`test::quantumAt` /
  `test::nextQuantumOf`): the same one returns the params' cached values.
- Store scheduled times as given and snap to the frame grid only when deciding an effect.

## Scheduled sources

- JS wrappers track the transitions they request themselves; only the end comes from native
  (the `ended` event).
- A paused source must still reach `updatePlaybackInfo` every quantum, because its stop time
  still applies: no early return.
- `StreamSourceNode` resumes through `start()`, so its override must keep `stopTime_`.
- `MediaElementAudioSourceNode` is a plain pass-through edge: never give it a pointer or side
  channel to the stream source; the route lives in JS (`useAudioSourceLoader`).
- `StreamSourceNode` reads decoded frames only through the reader `DecodingDaemon` hands
  out; a `SEEK_START` chunk or end of stream waits at the head for the next `processNode`.
  Pulling chunks elsewhere lost frames at every loop restart.
- A loop restart (`LOOP_START`) is read straight through with no stretcher reset; `currentTime`
  wraps when the restart is heard, not when it is read.
- Seeks are asynchronous: take the reader from `tryGetReader()` in every quantum, never store it.
  Decoder `seekToTime` must reject a non-finite target before clamping: `std::clamp` passes NaN
  through.
