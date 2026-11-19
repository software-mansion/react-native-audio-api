---
name: audio-nodes
description: >
  C++ audio node engine for react-native-audio-api. Covers the AudioNode class hierarchy, the processNode() audio-thread contract (no allocs, no locks, no blocking I/O), AudioParam a-rate/k-rate processing, cross-thread communication patterns (CrossThreadEventScheduler, IAudioEventHandlerRegistry), and a step-by-step checklist for implementing a new node end-to-end. Use this skill when implementing a new Web Audio API node, modifying audio graph traversal or processing logic, or debugging audio rendering artifacts. Trigger phrases: "add a new node", "implement AudioNode", "processNode", "audio thread", "AudioParam automation".
---

# Skill: AudioNodes

Golden references: `GainNode.h/.cpp` (effect node), `OscillatorNode.h/.cpp` (scheduled source). Mirror their structure for any new node. See [gainnode-example.md](gainnode-example.md) for an annotated header + .cpp.

**If spec defaults or parameter ranges are unclear → fetch https://webaudio.github.io/web-audio-api/ before writing any constructor code.**

---

## Directory Structure

```
common/cpp/audioapi/core/
├── AudioNode.h / .cpp               # Base class for all nodes
├── AudioParam.h / .cpp              # Automatable parameter
├── BaseAudioContext.h / .cpp        # Engine + node factory
├── AudioContext.h / .cpp            # Real-time context
├── OfflineAudioContext.h / .cpp     # Offline rendering context
├── sources/
│   ├── AudioScheduledSourceNode.h   # Base for start/stop sources (INTERNAL)
│   ├── AudioBufferBaseSourceNode.h  # Base for buffer playback (INTERNAL)
│   ├── OscillatorNode.h / .cpp
│   ├── AudioBufferSourceNode.h / .cpp
│   ├── AudioBufferQueueSourceNode.h / .cpp
│   ├── ConstantSourceNode.h / .cpp
│   ├── WorkletSourceNode.h / .cpp
│   └── RecorderAdapterNode.h / .cpp      # RecorderAdapterConsumer (recorder end) + the node
├── effects/
│   ├── GainNode.h / .cpp
│   ├── BiquadFilterNode.h / .cpp
│   ├── DelayNode.h / .cpp
│   ├── IIRFilterNode.h / .cpp
│   ├── StereoPannerNode.h / .cpp
│   ├── WaveShaperNode.h / .cpp
│   ├── ConvolverNode.h / .cpp
│   ├── WorkletNode.h / .cpp
│   ├── channel_merger/             # ChannelMerger internal input/output nodes (composite)
│   ├── channel_splitter/           # ChannelSplitter internal input/output nodes (composite)
│   └── PeriodicWave.h / .cpp        # Wave table (not a node)
├── analysis/
│   └── AnalyserNode.h / .cpp
├── destinations/
│   └── AudioDestinationNode.h / .cpp
├── inputs/
│   └── AudioRecorder.h / .cpp
└── utils/
    └── AudioGraphManager.h / .cpp
```

---

## The Audio Thread Contract

`processNode()` runs on the **audio thread** — the real-time rendering thread driven by the native audio driver (Oboe on Android, CoreAudio on iOS). This thread has strict requirements:

**MUST NOT in `processNode()`:**

- Allocate or free memory (`new`, `delete`, `malloc`, `free`, `std::vector::push_back` that grows, etc.)
- Acquire any mutex or lock (`std::mutex`, `std::lock_guard`, etc.)
- Make any blocking syscall (file I/O, socket, `sleep`, `wait`)
- Call into JavaScript — no JSI calls, no `callInvoker_->invokeSync()`
- Throw exceptions (or rely on exception unwinding paths that allocate)

**Preallocate everything in the constructor:**

```cpp
// Constructor — JS thread, allocations OK
GainNode::GainNode(const std::shared_ptr<BaseAudioContext> &context, const GainOptions &options)
    : AudioNode(context, options) {
  // Preallocate the AudioBuffer used during processing
  audioBuffer_ = std::make_shared<AudioBuffer>(channelCount_, context->getBufferSize());

  // Preallocate params — they own their internal AudioBuffer too
  gainParam_ = std::make_shared<AudioParam>(
      options.gain, -3.4028234663852886e+38f, 3.4028234663852886e+38f, context);
}

// processNode — audio thread, NO allocations
std::shared_ptr<AudioBuffer> GainNode::processNode(
    const std::shared_ptr<AudioBuffer> &processingBuffer,
    int framesToProcess) {
  // Already-allocated buffer reused each render quantum
  auto gainValues = gainParam_->processARateParam(framesToProcess, time);
  for (size_t i = 0; i < processingBuffer->getNumberOfChannels(); i++) {
    processingBuffer->getChannel(i)->multiply(*gainValues->getChannel(0), framesToProcess);
  }
  return processingBuffer;
}
```

---

## Processable State (seed-driven dependency pull)

Which nodes run each render quantum is decided by `AudioGraph::settleProcessableState()`, run inside `Graph::process()` after toposort/compaction and before the forward `iter()` pass. It is an **audio-thread-only** concern — never derived from HostGraph adjacency (that mutates on the JS thread under `nodesMutex_`).

`GraphObject::PROCESSABLE_STATE`:

- `ALWAYS_PROCESSABLE` — seed / pull root. Set in ctors of `AudioDestinationNode` and `AnalyserNode`. Never reset by settle.
- `CONDITIONAL_PROCESSABLE` — on this quantum because something processable downstream pulls it. Recomputed from scratch every quantum.
- `NOT_PROCESSABLE` — idle / disconnected / default.

Settle algorithm (allocation-free):

1. **Dependency pull**: depth-first from every `ALWAYS_`/`CONDITIONAL_PROCESSABLE` seed, mark each audio input `CONDITIONAL_PROCESSABLE` and continue from it. Uses `target_place` as an embedded stack and the state as the visited marker, so it is a single O(V+E) pass independent of array order.
2. **End-of-quantum demotion**: after `processInputs()`, each node that was `CONDITIONAL_PROCESSABLE` flips back to `NOT_PROCESSABLE` in `GraphObject::process()`. That replaces a global reset at the start of settle — nodes that ran last quantum are already idle when the next pull begins.

Key invariants:

- **Pull from `processableState_`, never `AudioNode::isProcessable()`.** A tail-bearing node (Delay/Convolver/Biquad) overrides `isProcessable()` to stay `true` while its tail drains after a disconnect; using that for the pull would wrongly re-activate its whole upstream cone. The tail node stays scheduled via that override; its `processableState_` is `NOT_PROCESSABLE`, so it correctly does not pull upstream.
- **`disable()` is sticky.** `AudioNode::disable()` sets `pendingDisable_`; the next `processInputs` zeroes the output and sets `excludeFromProcessablePull_`, so a finished source still wired to a live consumer is not re-activated by the every-quantum pull. Sources call `disable()` from the audio thread when playback finishes.
- **Cycles run only through a cycle breaker.** `GraphObject::canBreakCycle()` (true for `DelayNode`) is the one thing the graph knows about delays; a DelayNode is a single ordinary vertex. `HostGraph::addEdge` rejects a cycle only when it avoids every breaker (`hasPath(to, from, throughCycleBreakers=false)`). After every edge change `HostGraph::markCycleBreakers()` finds each breaker that reaches itself, and the event for that change writes `GraphObject::breaksCycle_`, so flags and edges change together. For a node with `breaksCycle_` set: the toposort skips its input edges (it sits BEFORE its inputs, so settle and compaction must not assume array order), `process()` calls `processReader()` (DelayNode only reads its ring), and after the whole graph rendered `BaseAudioContext::processGraph` runs `processAfterGraph()` → `processWriter()` (DelayNode writes the inputs at `max(delay, RENDER_QUANTUM_SIZE)`, the spec's in-cycle clamp). `processWriter` must write inputs straight into node state, never through the output buffer: two delays feeding each other read each other's output in that step. Outside a cycle the delay is one `processNode` (write, then read), so sub-quantum delays are exact with no ordering rule (issue #1491). Deleting a ghost needs no flag update: `markDeletions` deletes a node only when all its inputs go too, so a ghost on a breaker's cycle goes only together with that breaker.
- **Unrendered inputs are skipped, and orphaned cycles are collected.** `AudioGraph::advanceUnpulledNodes` records `rendersThisQuantum_`; `GraphObject::process` ignores inputs that do not render, because their buffers hold stale output and a tail-only consumer would otherwise never see silence. `markDeletions` assumes every orphaned node goes and withdraws the ones with a surviving input (or not destructible) until stable, which also removes a feedback loop whose nodes only wait on each other.
- **A param's `ownerNode` must be the vertex that is processed.** `AudioParamHostObject`'s `ownerNode` gets the `bridge -> owner` edge, which pulls the bridge and orders it first, except when the owner breaks a cycle: the toposort skips a breaker's input edges, so a DelayNode in a feedback loop can read `delayTime` before its bridge rendered this quantum (open PR #1492 review item). Verify graph-dependent behavior with a graph-level render (`DelayGraphTest`), not a `processNode` unit test.

---

## Class Hierarchy

```mermaid
classDiagram
  direction TD

  class AudioScheduledSourceNode {
    <<internal base>>
    start(when)
    stop(when)
  }
  class AudioBufferBaseSourceNode {
    <<internal base>>
    playbackRate AudioParam
    detune AudioParam
  }

  AudioNode <|-- AudioScheduledSourceNode
  AudioNode <|-- GainNode
  AudioNode <|-- BiquadFilterNode
  AudioNode <|-- DelayNode
  AudioNode <|-- IIRFilterNode
  AudioNode <|-- StereoPannerNode
  AudioNode <|-- WaveShaperNode
  AudioNode <|-- ConvolverNode
  AudioNode <|-- WorkletNode
  AudioNode <|-- AnalyserNode
  AudioNode <|-- AudioDestinationNode

  AudioScheduledSourceNode <|-- AudioBufferBaseSourceNode
  AudioScheduledSourceNode <|-- OscillatorNode
  AudioScheduledSourceNode <|-- ConstantSourceNode
  AudioScheduledSourceNode <|-- WorkletSourceNode

  AudioBufferBaseSourceNode <|-- AudioBufferSourceNode
  AudioBufferBaseSourceNode <|-- AudioBufferQueueSourceNode
```

### AudioRecorder (not an AudioNode)

`core/inputs/AudioRecorder` is a standalone `final` class, not part of the `AudioNode` hierarchy — it
feeds the graph through a `RecorderAdapterNode` instead of being processed by it.

It owns the session state machine as one `SessionState` value in a single lock-free atomic: a `Phase` for what
the input is doing (`Idle`, `Starting`, `Open`, `Rerouting`; the table of what holds in each is in
`AudioRecorder.h`) and `isPaused` for what `pause()`/`resume()` asked for, which holds through every
non-idle phase (a pause while the route is on its way makes the input open stopped). `pause()` records the pause and calls `input_->pause()` also when the system already stopped the input (an iOS interruption): on iOS that suspends the input, so the graph rebuilt when the interruption ends leaves the microphone off and nothing reaches the outputs until `resume()`. Keep the two
dimensions apart: a phase per combination (`StartingToPaused`, …) doubles every `switch` and makes a
user's pause look like an input transition. Only `setSessionState()` changes it; it arms the gate exactly when
`SessionState::feedsOutputs()` (`Open` and not paused), and `repointOutputsAt()`, which disarms the gate while
the outputs follow a new format, re-arms it only then. `start`/`stop`/`pause`/`resume`/`rerouteInput`
branch on the status, serialized by `controlMutex_`; add a phase for a new input state, never a separate
atomic beside `SessionState`. `start()` claims the session in the session manager and enters `Starting` before it acquires a route, so a start that cannot claim never touches routing (on Android that can bring the shared Bluetooth link up and down); both waits for a route (`Starting`, `Rerouting`) keep `isPaused` as the session's intent and, once the route is in, re-check what may have changed while the control mutex was released. `start()` gives up unless the phase is still `Starting` and `session_.id` is still the session it claimed (a stop, or a stop and a new start, came in between). `reopenInput()` gives up unless the phase is still `Rerouting` and `inputGeneration` is still the `closedGeneration` it bumped to (a stop, a new session or a later reroute moved it); it needs no session id, because ending a session also bumps the generation. Once the route is in and that re-check passes, both run the same `openInput(route, purpose)`: open, start unless paused, read the format, then prepare the outputs on the session's first opening (a failure fails the call) or re-point them on a later one (an output that cannot follow is reported and the session goes on), and enter `Open`. Change those steps there, never in one caller: they drifted apart once when each path had its own copy. On entry `reopenInput()` also ignores an event whose `openedGeneration` is not the current one, so a late notification of a closed opening reroutes nothing. A reroute during `Starting` is not dropped: the route the start waits for may predate the device change (Android's `AudioInputRouter` decides the device at acquire time), so `reopenInput()` bumps `inputGeneration` and `start()`, finding the generation moved once its route is in, releases that route and acquires again, opening only on a route that no reroute overtook (the same takeover rule `reopenInput()` applies to an earlier reroute). Prefer that to a flag replayed after the start: the input never opens on the old device. A reroute that cannot reopen the input ends the session with `stop(failedGeneration)`, the generation `reopenInput()` reported for its failed opening: `stop()` with a generation refuses once `inputGeneration` has moved, so a stale failure can never end the newer opening a later reroute or a new session made in the meantime. An output that cannot follow the reopened input's format does not end it: like `resume()` and `onInputFormatChanged()`, the reroute reports it (`RecorderConsumers::reprepare()` leaves it off for the session) and the session goes on. The session
registry keeps what it recorded, as for every stop. The session's data lives in one `SessionData` (the
atomic `SessionState`, session id, input generation, stream format; guarded by `controlMutex_`); put new
per-session data there, and anything that changes with the phase or the pause into `SessionState`. Everything that
happens to recorded frames lives in `RecorderConsumers` (`core/inputs/RecorderConsumers.h`, the
recorder's `consumers_`): a list of `AudioConsumer`s (`core/AudioConsumer.h`:
`prepare` / `consume(const AudioBuffer &, numFrames) -> Result` / `reprepare` / `close`) and this
session's `AudioFileWriter`, itself an `AudioConsumer` but kept apart and typed in `file_` (a new
writer per session, closed by `finalize` through `closeFile()`, which returns its files). All of
them are fed by one effects worker (an `AudioBufferOffloader` sized per format; `worker_.stop()`
is the drain); the writer queues into its own `AudioBufferOffloader`, so encoding and rotation
never stall the other consumers. `prepare` at start, `follow` on a format change (drain, then
`reprepare` each prepared consumer: by default `close` + `prepare`; the writer overrides it to keep
its file), `detach` at the end (drain, close every listed consumer, move the writer out unclosed),
`finalize` closes the file with no mutex held. Disabling the file mid-session drops the buffers
still queued for the effects worker.
A new consumer is an `AudioConsumer` subclass, never a new slot: `AudioRecorderCallback` (JS
`onAudioReady`, created by the installer's `createAudioReadyConsumer` and added by JS `onAudioReady`) and the adapter's `RecorderAdapterConsumer`
(added by JS `AudioRecorder.connect` through `addConsumer`, from the node HostObject's `consumer`
getter) are listed with `AudioRecorder::addConsumer` / `removeConsumer`; the recorder knows no
concrete consumer but the file. The adapter is split in two: `RecorderAdapterConsumer` owns the
ring buffers and the resampler (`prepare` sizes them, `consume` writes, `close` waits for a render
quantum in flight and frees them, `render` reads on the audio thread), and `RecorderAdapterNode` is
a plain `AudioNode` whose `processNode` calls `consumer_->render()`. They share only the consumer,
so the recorder never extends a graph node's lifetime; once the node is gone, its consumer's frames
reach no one. `RecorderConsumers` never calls a consumer concurrently nor on the audio thread (the
worker and control calls share `consumersMutex_`), so a consumer needs no locks of its own for those
calls. A consumer that another thread also reads synchronizes that side itself:
`RecorderAdapterConsumer::render()` runs on the graph's audio thread, against rings that lock
themselves and an `isInitialized_` / `currentProcesses_` guard on their lifetime (see
`thread-safety-itc`). Errors go through the recorder's one `EventCaller<RECORDER_ERROR>`, handed to `RecorderConsumers`
and from there to the file writer; `setOnError` is a single `assignCallbackId`. A listed consumer
never holds the event: a failed `consume()` returns `Err` and `RecorderConsumers::deliver` reports it
(the consumer stays prepared for the next frames). Only the file writer reports on its own, because its
encode and rotation errors happen on its own worker after its `consume()` returned. `RecorderConsumers`
does not synchronize its control calls: `AudioRecorder` makes them only under `controlMutex_` (the
audio thread's `write()` from `onInputFrames()` holds no mutex), and disarms the gate before `prepare()`, `reprepare()` and `detach()`, the only calls that start or stop
the worker (the audio thread reads `worker_` without a lock). When anything fails after
`start()` opened the input it ends the session like `stop()`: detach under the control mutex,
finalize without it, so no file stays open. Listed consumers stay listed across sessions (JS
`connect()` creates its adapter once). Test consumers through `RecorderConsumers`'s public
API (`RecorderConsumersTest.cpp`), not through a friend of the recorder.

The platform's part is only the capture stream behind `IRecorderInput` (`AndroidRecorderInput`,
`IOSRecorderInput`; created by `createPlatformRecorderInput()`, defined next to each). The input
reports its `StreamFormat` through `getCurrentFormat()`, which the recorder reads only after
`start()` (starting can reconfigure the input: the iOS engine rebuilds first when the hardware
changed). On iOS, attaching the input node needs the engine stopped and started again right
after, so `IOSRecorderInput::open()` stops, attaches and starts, rolling all of it back when it
fails, and `start()` only makes sure the engine runs (`startIfNecessary:`). Keep it that way when
`AudioEngine` takes over the stop-around-attach rule: `open()` then only attaches, and `start()`
is what starts an engine playback was not already running. The input hands frames to the
`RecorderInputGate` it was given (the recorder arms it only while recording and disarms it before
changing anything the audio thread reads), and reports what it did not cause through
`RecorderInputEvents` (`formatChanged` for an iOS route change, `lost` for an Android disconnect,
`failed`); events carry the generation of the opening they come from and are dropped once that
opening has ended. Add shared recorder behavior to `AudioRecorder`, not to one input. State a
consumer already owns stays with the consumer: the adapter's ring layout
(`RecorderAdapterConsumer::prepare`) and the session's file paths (returned by
`AudioFileWriter::closeFile()`) are not mirrored in the recorder.

---

### AudioScheduledSourceNode (internal only — not exposed to JS directly)

Base class for source nodes that have a scheduled start and stop time. **Not instantiated directly.**

```cpp
// Playback state machine
enum class PlaybackState {
  UNSCHEDULED,      // before start() called
  SCHEDULED,        // start() called, waiting for startTime_
  PLAYING,          // actively producing audio
  PAUSED,           // silent, position kept; stopTime_ still applies
  STOP_SCHEDULED,   // stop() called, waiting for stopTime_
  FINISHED          // done, node will be disabled
};
```

Pausing is a state, not a stop. `pause()` / `resume(when)` move a node into and out of `PAUSED`. Only the HostObjects of sources that offer pausing call them: `AudioBufferQueueSourceNodeHostObject` maps its JS `pause` / `resume` straight onto them, with no forwarding methods on the node. Never fake a pause with `stop(0)`, `UNSCHEDULED`, or a side flag: `stop()` on a started node takes the stop-before-start branch, whose `AudioNode::disable()` excludes the node from the pull for good, so a later resume renders silence (the 1.0.0 queue-source bug). The rules `PAUSED` carries:

- `stopTime_` is an absolute context time and survives a pause. `updatePlaybackInfo` finishes a paused node in the quantum holding its stop time; `resume(when)` keeps the node paused when the stop time is not after `when`.
- `stop(when)` while paused only records `stopTime_` (there is no start to compare against).
- `canBeDestructed()` is true while paused: only the JS handle can resume the node.
- `AudioFileSourceNode` resumes through `start()` (its JS `play()`), not `resume()`: the base `start()` keeps `stopTime_`, and a stop time already passed ends the node a quantum later without audio.
- `MediaElementAudioSourceNode` is a plain one-input pass-through: an `<Audio>` tag's file source reaches it through an ordinary graph edge, so lifetime and silence follow the normal graph rules (a node is removed only when its inputs go too). Do not give it a pointer to the file source or a side channel to pull from: the earlier design did (raw `AudioFileSourceNode *`, a binding id, a `canBeDestructed()` override tied to the source's pause state), and it crashed on the audio thread once the graph freed the file source first, left the media node in the graph forever after a play-to-end, and lost the route on the replacement source `<Audio>` spawns after every playthrough. The route lives in JS: `useAudioSourceLoader` keeps the tag's output (`mediaElementSourceRef`) and hands it to every file source it spawns (`AudioFileSourceNode.setOutput`); the TS `MediaElementAudioSourceNode` takes the tag over in its constructor for good. That matches the spec ("the rendered audio will no longer be heard directly", from creation, not from `connect()`) and Chrome, which also throws `InvalidStateError` for a second node on the same element, even after the first is disconnected or its context closed — the spec itself does not require that error.
- A paused source must still reach `updatePlaybackInfo` each quantum. An early return for "paused" ahead of it (the old `filePaused_` check in `renderPreflight`) hides a stop time from the render path while the node stays connected.

`hasEnded()` is the one piece of this state readable off the audio thread (an atomic set before `ENDED` is dispatched, exposed as the `hasEnded` HostObject getter). JS wrappers that guard calls by state keep the transitions they request themselves, because native applies `start`/`pause`/`resume` a quantum after the call, and read only the ending from native.

Subclasses call `updatePlaybackInfo(currentTime, framesToProcess)` at the top of `processNode()` to transition the state machine and handle sample-accurate start/stop.

When the node finishes, `AudioScheduledSourceNode::disable()` fires `ENDED` through its `EventCaller` (`dispatchEmptyFromAudioThread`); a node that will never render (stop-before-start) defers it with `EventCaller::deferEmpty` instead — see `thread-safety-itc`.

A source only advances its state machine while it is being pulled. Once disconnected (no processable consumer) it is skipped by `iter()`, so a stop frame that has not rendered yet would never be observed and the node would stay PLAYING, never fire `ended` and never satisfy `canBeDestructed()` — the graph then keeps it forever (stretcher queues, params, scratch buffers). `GraphObject::advanceWithoutRender(currentSampleFrame)` closes that gap: `Graph::advanceUnpulledNodes` calls it each quantum for every node left out of the processable set, and `AudioScheduledSourceNode` overrides it to finish once the stop frame is strictly before the quantum (same transition as the render path's "first silent quantum" branch; Chromium does the same in `AudioScheduledSourceHandler::HandleStoppableSourceNode`). Keep the render path authoritative: the graph never calls this hook on a pulled node. The one caller besides the graph is `AudioBufferBaseSourceNode::processNode`, for a pulled source with nothing to render (empty queue): it returns before `updatePlaybackInfo`, so without the call a stop time would never be reached. A disconnected source that was never stopped still has no stop frame and stays alive until `stop()` or the JS wrapper dies.

Pitfalls:

- `start(double)` in this base class is a separate overload from `AudioBufferSourceNode::start(when, offset, duration)`. Calling `node->start(when)` on an ABSN skips the derived logic; the HostObject always passes three arguments, and so must tests.
- `stop()` on a `FINISHED` node is ignored. JS does not guard a repeated `stop()`, and honouring it would take the stop-before-start branch again and fire a second `ended`.
- `AudioBufferBaseSourceNode::processNode` is `final` and returns early on `isEmpty()`. Whether a started-but-empty source ends there (`ended` fires) is `endsWhenStartedEmpty()`: the base default is true (spec: a null buffer forces `stop = currentTime`); `AudioBufferQueueSourceNode` overrides it to false because an empty queue is waiting for the next enqueue. The check runs per quantum on the audio thread on purpose, because the buffer setter legitimately acquires content assigned after `start()` but before the first render.

---

## processNode() Signature

```cpp
protected:
  /// @note Audio Thread only
  virtual std::shared_ptr<AudioBuffer> processNode(
      const std::shared_ptr<AudioBuffer> &processingBuffer,
      int framesToProcess) = 0;
```

- `processingBuffer` — already contains the mixed input from all connected input nodes. Modify in-place and return it.
- `framesToProcess` — number of samples per channel to process, typically 128 (RENDER_QUANTUM_SIZE).
- Called by `AudioNode::processAudio()` which handles input mixing, channel count modes, and deduplication (via `lastRenderedFrame_`).

---

## Thread Annotations in Header Files

**Annotate every method with the thread it is safe to call from.** Use comments in the header:

```cpp
class MyNode : public AudioNode {
 public:
  /// @note JS Thread only
  void setSomething(float value);
  float getSomething() const;

 protected:
  /// @note Audio Thread only
  std::shared_ptr<AudioBuffer> processNode(
      const std::shared_ptr<AudioBuffer> &processingBuffer,
      int framesToProcess) override;
};
```

In `AudioParam.h` the pattern is:

```cpp
/// @note JS Thread only
[[nodiscard]] inline float getValue() const noexcept { ... }
void setValue(float value);
void setValueAtTime(float value, double startTime);

/// Audio-Thread only methods (idempotent per quantum — see below)
std::shared_ptr<DSPAudioBuffer> processARateParam(int framesToProcess, double time);
float processKRateParam(double time); // k-rate is quantum-wide
```

---

## AudioParam — Automatable Parameters

Every automatable property (frequency, gain, detune, Q, etc.) is an `AudioParam`.

```cpp
gainParam_ = std::make_shared<AudioParam>(
    defaultValue,
    minValue,
    maxValue,
    context
);
```

### A-rate vs K-rate

- **A-rate (audio-rate)**: one value per sample — use when the parameter can change significantly within a render quantum (e.g. frequency modulation)

  ```cpp
  // Call processARateParam() for per-sample values — returns AudioBuffer, no allocation
  auto gainValues = gainParam_->processARateParam(framesToProcess, time);
  float *values = gainValues->getChannel(0)->getData();
  // values[i] is the gain for frame i
  ```

- **K-rate (control-rate)**: one value per render quantum — use when the parameter changes slowly
  ```cpp
  // Call processKRateParam() for a single quantum-wide value
  float gain = gainParam_->processKRateParam(time);
  // Single value for the whole block
  ```

### Param class hierarchy & idempotency

`AudioParam` and `CompositeAudioParam<CombineFunction>` both derive from the abstract
`GeneralizedAudioParam` base (`core/GeneralizedAudioParam.h`), which owns the nominal
range, the a-rate `outputBuffer_`, and the per-quantum memoization state, and centralizes
clamping via `finalizeKRate` / `finalizeARate`.

- **`AudioParam`** — the only JS-connectable param; owns `inputBuffer_` (BridgeNode modulation).
- **`CompositeAudioParam<Fn>`** (`core/CompositeAudioParam.hpp`) — represents a spec
  `computedValue` (e.g. `computedOscFrequency`). `Fn` is a pure, captureless free function
  (defined in the owning node's header, next to the composite member) taking float children
  and returning float; its arity is deduced. It processes each child, folds `Fn` over them,
  and clamps to its own nominal range. No `inputBuffer_`.

`processKRateParam(time)` / `processARateParam(frames, time)` are **idempotent**: a repeat
call with the same arguments returns the cached result and does **not** re-consume modulation.
This is why a composite and a node can both read the same child param in one quantum. It also
means `processNode()` should read `context->getCurrentTime()` **once** and thread that same
`double` into every param call so the cache keys match (the context clock is constant within a
quantum). Consequently, unit tests that re-process the same node must advance the clock (e.g.
`context->processGraph(buffer.get(), frames)`) between renders.

**Clamping (§ 1.6.3):** automation intrinsic values are computed **without** clamping (see
`getValueAtTimeUnmodulated` / `ParamRenderQueue`). Clip only in `finalizeKRate` /
`finalizeARate` after adding modulation — never on the intrinsic alone before modulation.

**Automation timing model (scheduled times, snapped on demand):** a `RenderParamEvent` stores
only its scheduled `startTime`/`endTime`, and `calculateValueAtTime` interpolates on them unmodified
(the spec defines the formulas on real times; a ramp between two times inside one frame must still
interpolate on those times — WPT `audioparam-close.html`). Effect boundaries live on the frame grid
instead: `ParamRenderQueue::computeValueAtTime` calls `snapToSampleFrameTime`
(`std::round(t * sampleRate) / sampleRate`) on the scheduled times whenever it decides which event
is in effect, matching Blink and the WPT reference's `timeToSampleFrame`. Nothing stores the
snapped values, so resolving neighbours (`resolveEventValues`, `cancelAndHoldAtTime`) only ever
touches the scheduled times. A queued event supersedes the current one as soon as its snapped
start is due, even mid-ramp; ramps stay active until their scheduled end, other finite events end
on their snapped end. On the evaluation side, `processARateParam` derives each sample's time as
`(quantumStartFrame + i) / sampleRate` — never accumulate `time += 1/sampleRate`, the ULP drift
lands boundaries one frame late.

**Never snap an automation time through an integer type.** `snapToSampleFrameTime` rounds in
`double` instead of reusing `dsp::timeToSampleFrame`, which returns a frame index as `size_t`.
Automation times are unvalidated user input: nothing in `AudioParam` or its host object rejects
negative or absurd values, and WPT schedules ramps at `1e300` (`audioparam-large-endtime.html`).
A `double → size_t → int` round trip on that is undefined behaviour, and in practice produced a
small _negative_ time that sorted the event ahead of everything legitimately scheduled. The same
unguarded cast is still reachable from `AudioScheduledSourceNode`'s `startTime_`/`stopTime_`
conversions.

**Param queue capacity:** both param event queues (`ParamRenderQueue` on `AudioParam`,
`ParamControlQueue` on the host object) are bounded by `AUDIO_PARAM_MAX_QUEUED_EVENTS` and
**silently drop** events past capacity (`BoundedPriorityQueue::push` returns false, nobody
checks). Automation scheduled far ahead must fit entirely; the WPT audioparam suites queue
100 events per file. Symptom of overflow: automation freezes at the last accepted event.

### JS → Audio Thread parameter updates

`CrossThreadEventScheduler<T>` is a lock-free SPSC channel. When JS calls `param.setValueAtTime(...)`, it enqueues a lambda on the scheduler. The audio thread drains the queue at the start of each `processARateParam` / `processKRateParam` call.

```cpp
// JS-thread (in AudioParam):
void AudioParam::setValueAtTime(float value, double startTime) {
  eventScheduler_.scheduleEvent([value, startTime](AudioParam &param) {
    param.eventsQueue_.insertEvent(...);
  });
}

// Audio-thread (inside processARateParam):
eventScheduler_.processAllEvents(*this);  // drain all pending events
```

**Important**: HostObject setters forward to the node/param asynchronously through this scheduler. By the time `processNode()` runs, the queued update may or may not have been applied yet, depending on timing. Design accordingly — never assume immediate consistency.

---

## Cross-Thread Communication Patterns

### JS → Audio (parameter/graph updates)

Use `CrossThreadEventScheduler` (lock-free SPSC queue). See `utils/CrossThreadEventScheduler.hpp`.

### Audio → JS (events like `ended`, `loopEnded`, `positionChanged`)

Use `IAudioEventHandlerRegistry::invokeHandlerWithEventBody()` which internally calls `callInvoker_->invokeAsync()` — this safely schedules the JS callback on the JS thread from the audio thread.

```cpp
// Audio-thread: fire 'ended' event
audioEventHandlerRegistry_->invokeHandlerWithEventBody(
    AudioEvent::ENDED, {});
```

Callback IDs are stored as `std::atomic<uint64_t>` on the node. `0` means no listener registered.

### JS → Audio (graph mutations: connect/disconnect)

All graph mutations are queued via `AudioGraphManager` using its own SPSC channel (`addPendingNodeConnection`, `addPendingParamConnection`). The audio thread calls `graphManager_->preProcessGraph()` before each render pass to apply pending changes.

### Settable channel attributes (channelCount / channelCountMode / channelInterpretation)

These are mutable after construction. `AudioNode` (core) exposes virtual `setChannelCount` / `setChannelCountMode` / `setChannelInterpretation`. `channelCount` and `channelCountMode` are read only on the host thread during negotiation, so the JSI setter updates the core field directly then calls `HostNode::renegotiate()` → `Graph::renegotiateNodeChannels()` → `HostGraph::renegotiateNodeChannels()` (reuses `collectNegotiations` + an `AGEvent` buffer swap, self-drain aware when there is no audio/render consumer — offline construction/suspend and realtime suspended/stopped windows). When `AudioBufferSourceNode` `setBuffer` changes channel width, update `outputChannelNumber_` together with the buffer then `renegotiate()` so MAX/CLAMPED_MAX downstream nodes update; the audio event still installs the prebuilt buffer (no audio-thread alloc). `channelInterpretation` is read on the audio thread in `processInputs` (`getInputBuffer()->sum(*input, channelInterpretation_)`), so it MUST be applied via `scheduleAudioEvent`, not mutated directly.

Negotiation decides whether to queue a buffer swap by comparing against `HostVertex::pendingChannelCount` (the width of the last swap queued, seeded in `HostGraph::addNode`), never against the live `getNegotiatedBuffer()`. On a running context every event queued in one JS task lands in the same render quantum, so the live buffer has not seen earlier swaps from the batch yet: a node going 2 → 1 → 2 would see the live 2, skip the second swap, and keep the queued 1 (issue #1332, e.g. `source.connect(gain); source.buffer = stereo;`). The width a node presents to its consumers is derived on demand as `getOutputChannelNumber().value_or(pendingChannelCount)`; it is not cached per pass, so a negotiation pass only walks upstream (`outputs`) from the changed nodes — inputs outside that walk are already current. Inputs inside it are not: in a triangle (`A → C`, `A → B → C`) the walk can reach C before B, so `collectNegotiations` first collects the walked nodes in post-order (`collectAffectedPostOrder`) and computes them in reverse, which is topological — every node after each input the same pass renegotiates (`GraphTest.RenegotiateNode_TriangleReadsSiblingAfterItNarrows`). Never compute a node while walking. A feedback loop (always through a `canBreakCycle()` node) has no topological order, so one of its nodes reads an input before the pass updates it; when the walk holds such a node, the pass repeats until no pending width changes, and buffers are allocated only afterwards, for nodes whose final width differs (`DelayGraphTest.ChannelCountPropagatesAroundAFeedbackLoop`). Per-channel state that must be as wide as the negotiated buffer (DelayNode's delay ring) goes through `AudioNode::buildNegotiatedStorage` (JS thread, built next to the buffer from the node's own _pending_ storage, not the live one) and `exchangeNegotiatedStorage` (audio thread, same event as the buffer swap); never resize such state on the audio thread. A source (`getNumberOfInputs() == 0`, `ownsOutputBuffer`) is never given a buffer by the graph: it swaps `audioBuffer_` itself, in the same audio event as the content that defines its width, so the two can never disagree on the audio thread. A pass never reaches a source: `connect()` rejects it as a destination (`HostGraph::addEdge` asserts this — it has no guard of its own, so C++ tests calling it raw must respect it too) and `renegotiateNodeChannels(source)` starts the pass at the source's outputs. The same rule applies to any new host-side "is a swap needed?" check.

### Output channel number vs `channelCount` (sources)

`channelCount` is the spec's input-mixing attribute and never decides how many channels a node emits. `AudioNode` keeps a separate atomic `outputChannelNumber_` (`getOutputChannelNumber()`), initialised from `AudioNodeOptions::outputChannelNumber` and falling back to `channelCount` for nodes whose output follows their negotiated input layout. `HostGraph` negotiation reads each input's `getOutputChannelNumber()` and falls back to its pending negotiated width only when that is `nullopt` (`pendingOutputChannelNumber` in `HostGraph.cpp`), so a spec-default `channelCount = 2` oscillator still negotiates a mono downstream buffer. Rules:

- A node that always emits one channel (Oscillator, ConstantSource) derives its options from `MonoSourceNodeOptions`; do not lower `channelCount` or override `setChannelCount` to fake it.
- A source that learns its width later (AudioBufferSource, AudioFileSource, AudioBufferQueueSource, RecorderAdapter) writes `outputChannelNumber_` in the same step it swaps `audioBuffer_`, never `channelCount_`.
- When the host object schedules that swap (AudioBufferSourceNode `setBuffer`), it must first call `setOutputChannelNumber()` on the host thread and `renegotiate()`, otherwise downstream MAX / CLAMPED_MAX nodes negotiate against the stale width until the audio event lands (this broke the StereoPanner WPT `stereopannernode-panning` test when it lived on `updateChannelCount`). Never route this through `updateChannelCount`: that changes the JS-visible `channelCount` attribute.
- Read the emitted width from `getOutputChannelNumber()` on any thread; the buffer pointer itself is audio-thread only.

### Idle nodes and stale output buffers

`AudioGraph::iter()` filters to `isProcessable()` nodes, so an idle node keeps an earlier quantum's samples in its output buffer. Nothing zeroes them: `GraphObject::collectInputBuffers` skips every input whose `rendersThisQuantum_` is false, so consumers never mix them (re-summing them broke the `audionode-channel-rules` ~170-node WPT test).

Do **not** gate `GraphObject::process()` on `isProcessable()` of inputs: CONDITIONAL nodes demote themselves to `NOT_PROCESSABLE` at the end of their own `process()` call, before downstream consumers run in the same topological pass — an `isProcessable()` gate would drop every live conditional input every quantum.

`AudioNode::disable()` defers through `pendingDisable_` so the finishing quantum's output is still mixed; the next `processInputs` zeroes the output, sets `excludeFromProcessablePull_` (settle never re-activates it) and returns. Tail-bearing nodes (Delay/Convolver/Biquad) stay `isProcessable()` via the tail override until the impulse decays.

---

## Implementing a New Node — Checklist

1. **Subclass the right base**
   - `AudioNode` — standard effect or analysis node
   - `AudioScheduledSourceNode` — source with start/stop scheduling
   - `AudioBufferBaseSourceNode` — source that plays back an AudioBuffer with pitch control
     With `pitchCorrection` the WSOLA stretcher holds ~30 ms of audio, so the node must outlive its last sample. It does that itself (`stretchTailFramesLeft_`): once the processor reports the source ran dry it keeps the node playing and feeds the stretcher the zero-filled input until `WsolaTimeStretcher::latencyTailFrames` are consumed. Never pad the buffer with silence to get the same effect — that forces a private copy per node and breaks buffer sharing with the JS-facing `AudioBuffer`.

2. **Header file** (`core/<category>/MyNode.h`)
   - Annotate every method with `/// @note JS Thread only` or `/// @note Audio Thread only`
   - Declare `processNode()` in `protected:`
   - Declare `AudioParam` members for automatable properties
   - Preallocate all buffers you'll need in `private:` state

3. **Constructor** (runs on JS thread)
   - Call `AudioNode(context, options)` base constructor with correct `numberOfInputs`, `numberOfOutputs`
   - Create all `AudioParam` instances with correct default/min/max values from the Web Audio spec
   - Preallocate any DSP state buffers (IIR delay lines, ring buffers, etc.)
   - Do NOT call `context_->...` in `processNode()` for anything that could block

4. **processNode()** (runs on audio thread)
   - Call `context_.lock()` to get a `shared_ptr<BaseAudioContext>` — return early if null
   - Call `context->getCurrentTime()` for automation timing
   - Use `processARateParam()` or `processKRateParam()` to read param values
   - Process samples in-place on `processingBuffer`
   - No allocations, no locks, no blocking I/O

5. **HostObject** (see the `host-objects` skill)
   - Create `MyNodeHostObject` extending `AudioNodeHostObject`
   - Add factory method to `BaseAudioContextHostObject` (`createMyNode`)
   - Add factory method to `BaseAudioContext` C++ class

6. **TypeScript API** (see the `turbo-modules` skill)
   - Add TS class in `src/core/`
   - Export from package index

7. **Spec compliance**
   - Check the Web Audio API spec for default values, parameter ranges, and behavior
   - See `web-audio-api` skill

8. **Tests and docs** — see the `flow` skill

See [full GainNode example](gainnode-example.md) for a complete header + .cpp reference implementation.

---

## Web Audio API Spec Reference

All node behavior (parameter names, default values, valid ranges, processing semantics) must match the spec:

- https://webaudio.github.io/web-audio-api/

Key spec-defined constraints already encoded in the codebase:

- `AudioParam` min/max values come from spec tables
- `GainNode.gain` default = 1.0, no clamping
- `BiquadFilterNode.frequency` default = 350 Hz, range [Nyquist - epsilon, Nyquist]
- `OscillatorNode.frequency` default = 440 Hz
- Render quantum = 128 frames

---

_Maintenance: see [maintenance.md](maintenance.md)._
