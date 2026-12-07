---
name: audio-nodes
description: >
  C++ audio node engine for react-native-audio-api: the AudioNode hierarchy, the processNode()
  audio-thread contract, AudioParam a-rate/k-rate processing, graph processing order, channel
  negotiation, scheduled sources, and where a new node is wired end to end. Use when implementing a
  new Web Audio API node, changing graph traversal or processing logic, or debugging rendering
  artifacts. Trigger phrases: "add a new node", "implement AudioNode", "processNode", "audio thread",
  "AudioParam automation", "scheduled source", "channel count", "cycle breaker".
---

# Audio nodes

Golden references: `core/effects/GainNode.h` (effect), `core/sources/OscillatorNode.h` (scheduled
source). Read `core/AudioNode.h` for the lifecycle; threading rules are in `thread-safety-itc`.

## Adding a node

- Fetch the node's section of https://webaudio.github.io/web-audio-api/ before writing the
  constructor when defaults, ranges or channel rules are unclear.
- Find every touchpoint by grepping a similar node, e.g.
  `git grep -l GainNode`: C++ node, options + parser, HostObject, context factory, TS class,
  `jsi-interfaces.ts`, `types.ts`, `api.ts` / `api.web.ts`, web-core, mock, C++ test, audiodocs.
- A node needs no TurboModule method; it is created through `BaseAudioContextHostObject`.

## Graph processing

- Pull from `processableState_`, never `isProcessable()`: tail nodes would re-activate their whole
  upstream cone. Likewise don't gate `GraphObject::process` on inputs' `isProcessable()`; a
  conditional node demotes itself before its consumers run.
- Cycles: only a node with `canBreakCycle()` may close a loop. Its `processWriter` writes into
  node state, never into the output buffer, and runs after `processReader`.
- Channel negotiation compares against `pendingChannelCount`. Sources swap their own buffer.
  Mono sources derive `MonoSourceNodeOptions`; a source whose width is known late writes
  `outputChannelNumber_` with a buffer swap, and its HostObject calls `setOutputChannelNumber` and
  renegotiates before scheduling, never through `updateChannelCount`.

## AudioParam

- `process*Param` is idempotent per (frames, time): read `getCurrentTime()` once per
  `processNode` and pass that value to every param. Tests must advance the clock.
- Clamp only after modulation (`finalizeKRate` / `finalizeARate`), never the intrinsic value.
- Store scheduled times as given and snap to the frame grid only when deciding an effect; never
  accumulate `time += 1 / sampleRate`.

## Scheduled sources

- `hasEnded` is the only state JS may read across threads; JS wrappers track their own requested
  transitions.
- A paused source must still reach `updatePlaybackInfo` every quantum: no early return.
- `advanceWithoutRender` closes the unpulled-stop gap; the render path stays authoritative.
- `AudioFileSourceNode` resumes through `start()` and keeps `stopTime_`.
- `MediaElementAudioSourceNode` is a plain pass-through edge: never give it a pointer or side
  channel to the file source; the route lives in JS (`useAudioSourceLoader`).
- Pitch-correction tail: the node outlives its last sample via `stretchTailFramesLeft_`; never pad
  the buffer with silence.

The recorder (`core/inputs/`) has its own rules: see the `audio-recorder` skill.
