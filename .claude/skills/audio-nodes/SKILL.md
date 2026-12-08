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
GainNode::GainNode(float sampleRate, const GainOptions &options)
    : AudioNode(sampleRate, options) {
  // Preallocate params — they own their internal AudioBuffer too
  gainParam_ = std::make_shared<AudioParam>(
      options.gain, -3.4028234663852886e+38f, 3.4028234663852886e+38f, sampleRate);
}

// processNode — audio thread, NO allocations
void GainNode::processNode(const RenderQuantum &quantum) {
  // Already-allocated buffer reused each render quantum
  auto gainValues = gainParam_->processARateParam(quantum);
  for (size_t i = 0; i < audioBuffer_->getNumberOfChannels(); i++) {
    audioBuffer_->getChannel(i)->multiply(*gainValues->getChannel(0), quantum.frames);
  }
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
- **Never keep another object's `HostVertex *`.** Only a vertex's owner (its `HostNode`) may hold it: the vertex is deleted once that owner is released, and a new vertex can reuse the address. Anything else keeps the node's `NodeHandle` as a `weak_ptr`, locks it when needed and calls `Graph::vertexOf` (a held handle keeps the vertex from being collected). `AudioParamHostObject::owner_` works this way, because JS may keep `node.gain` after dropping `node`; the TS `AudioParam` does not hold its owner.
- **A node co-owns what it reads while rendering, unless the context owns it.** `BridgeNode` holds its `AudioParam` and `PannerNode` holds its `AudioListener` as `shared_ptr`s: their other owners are HostObjects that JS releases in any order, possibly mid-render. The context needs no co-owner: it owns the graph that owns the node, and every HostObject that reaches a node keeps the context alive (`BaseAudioContext::getGraph()` returns a pointer that owns the context). Nodes and params do not store the context at all: their constructors take what they need from it while being built (`AudioNode` and every `AudioParam` take the immutable sample rate as a `float`), render code reads the clock from the `RenderQuantum` a render hook is handed and never sees the context, and HostObjects reach the context through their own `context_` for anything on the control thread (scheduling, `getCurrentTime()`).
- **An audio-thread setter never assigns over a heap-owning member.** JS may already have released the old value, so the swap can hold its last reference: hand it to the disposer (`disposer.dispose(std::exchange(member_, std::move(value)))`), and make the event lambda `mutable` and move its capture in, so the lambda holds nothing when it is destroyed. `OscillatorNode::replacePeriodicWave`, `WaveShaperNode::setCurve` and `ConvolverNode::setBuffer` follow this; cover a new one with an `AudioThreadGuard::Scope` test expecting zero violations (skipped under sanitizers, where the guard is off). Where the disposer comes from: such a setter takes a `utils::Disposer<DISPOSER_PAYLOAD_SIZE> &` as its last parameter and the event lambda passes `*context.getDisposer()`. What a node drops while rendering goes to `*quantum.disposer` instead: the buffer sources hand theirs over in `disposeSpentBuffers`, which `AudioBufferBaseSourceNode` calls after every quantum it renders (`processNode`) and once when it finishes unrendered (`advanceWithoutRender`, where no buffer is ever used up), so `disable()` frees nothing and no node keeps a disposer member. The queue's processor splices each used-up buffer into a list the node empties there. A disposed value travels as raw bytes (`DisposalPayload` copies its storage), so only dispose types that survive a byte copy (`shared_ptr`, `unique_ptr`, `vector`); a `std::list` points back at its own sentinel and crashes the worker. No node method takes the context to reach the disposer.
- **Anything a setter needs that must be built or looked up on the context happens on the JS thread, before the event.** `BaseAudioContext::getBasicWaveForm` builds a wave on first use and its cache is unsynchronized, so the `type` setter of `OscillatorNodeHostObject` fetches the wave and the event only installs it (`OscillatorNode::setType(type, wave, disposer)`).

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
feeds the graph through a `RecorderAdapterNode` instead of being processed by it. Its session phase
machine, `RecorderConsumers` (the `AudioConsumer` list and the file writer), the split adapter
consumer/node, and the platform `IRecorderInput` are described in [audio-recorder.md](audio-recorder.md).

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

Pausing is a state, not a stop. `pause()` / `resume(when)` move a node into and out of `PAUSED`. Only the HostObjects of sources that offer pausing call them: `AudioBufferQueueSourceNodeHostObject` maps its JS `pause` / `resume` straight onto them, with no forwarding methods on the node. Never fake a pause with `stop(0)`, `UNSCHEDULED`, or a side flag: a stop time of 0 has always passed, so the node finishes in the next quantum and its `disable()` excludes it from the pull for good; a later resume renders silence (the 1.0.0 queue-source bug). The rules `PAUSED` carries:

- `stopTime_` is an absolute context time and survives a pause. `updatePlaybackInfo` finishes a paused node in the quantum holding its stop time; `resume(when)` keeps the node paused when the stop time is not after `when`.
- `stop(when)` only records `stopTime_`, in every state but `FINISHED`. The render path (`updatePlaybackInfo`) or, for a node nobody pulls, `advanceWithoutRender()` ends the node once the clock gets there, always through the virtual `disable()`, so subclass cleanup (releasing buffers, stopping the decoder daemon) runs for every stop. JS `stop()` passes 0.
- A stop time at or before the start time means the node never plays: it stays `SCHEDULED` (so not destructible) until the stop time and ends then.
- `canBeDestructed()` is true while paused: only the JS handle can resume the node.
- `AudioFileSourceNode` resumes through `start()` (its JS `play()`), not `resume()`: the base `start()` keeps `stopTime_`, and a stop time already passed ends the node a quantum later without audio.
- `MediaElementAudioSourceNode` is a plain one-input pass-through: an `<Audio>` tag's file source reaches it through an ordinary graph edge, so lifetime and silence follow the normal graph rules (a node is removed only when its inputs go too). Do not give it a pointer to the file source or a side channel to pull from: the earlier design did (raw `AudioFileSourceNode *`, a binding id, a `canBeDestructed()` override tied to the source's pause state), and it crashed on the audio thread once the graph freed the file source first, left the media node in the graph forever after a play-to-end, and lost the route on the replacement source `<Audio>` spawns after every playthrough. The route lives in JS: `useAudioSourceLoader` keeps the tag's output (`mediaElementSourceRef`) and hands it to every file source it spawns (`AudioFileSourceNode.setOutput`); the TS `MediaElementAudioSourceNode` takes the tag over in its constructor for good. That matches the spec ("the rendered audio will no longer be heard directly", from creation, not from `connect()`) and Chrome, which also throws `InvalidStateError` for a second node on the same element, even after the first is disconnected or its context closed — the spec itself does not require that error.
- A paused source must still reach `updatePlaybackInfo` each quantum. An early return for "paused" ahead of it (the old `filePaused_` check in `renderPreflight`) hides a stop time from the render path while the node stays connected.
- `AudioFileSourceNode` takes decoded frames only through `DecodedFrameReader` (`decoding/`), which turns the daemon's chunks into a stream. A read never crosses a boundary: a `DISCONTINUOUS` chunk (seek target, loop restart) or the end of the stream stays at the head until `processNode` handles it at the top of the next quantum, in one place for all three fill modes. Do not pull chunks from the frame channel elsewhere on the node; the earlier hand-rolled plumbing (a pre-read chunk, a stashed tail and extra reads inside the stretch accumulator) lost frames at every loop restart. The reader must stay untouched while `SeekDecoderDaemon::isSeekPending()`: the daemon drains the same receiver from its thread during a seek and releases that gate only after the drain.

`hasEnded()` is the one piece of this state readable off the audio thread (an atomic set before `ENDED` is dispatched, exposed as the `hasEnded` HostObject getter). JS wrappers that guard calls by state keep the transitions they request themselves, because native applies `start`/`pause`/`resume` a quantum after the call, and read only the ending from native.

Subclasses call `updatePlaybackInfo(quantum.startFrame, audioBuffer_, quantum.frames, startOffset, nonSilentFrames)` at the top of `processNode()` to transition the state machine and handle sample-accurate start/stop.

When the node finishes, `AudioScheduledSourceNode::disable()` fires `ENDED` through its `EventCaller` (`dispatchEmptyFromAudioThread`). A stop at or before the start does not finish the node in `stop()` (a later `stop()` may still replace it, per spec): the node stays SCHEDULED and `updatePlaybackInfo` (or `advanceWithoutRender` when nothing pulls it) finishes it and fires `ENDED` once the clock reaches the stop time — see `thread-safety-itc`.

A finished source hands what it no longer needs to `RenderQuantum::disposer` from the render that finished it (`processNode` or `advanceWithoutRender`; nodes hold no context, so `disable()` cannot reach a disposer): the node itself lives until JS garbage-collects its HostObject, which can be long after the end (the `<Audio>` tag replaces its file source after every end). `AudioBufferSourceNode::disposeSpentBuffers` disposes its buffer; `AudioFileSourceNode::releaseDecoder()` disposes its decoder daemon (whose destructor joins the decoding thread, so it must not run on the audio thread) and its `DecodedFrameReader`, which share the frame channel (about 4 MB). Every use of a member released this way checks it for null (`renderPreflight` renders silence without a decoder, so `start()` after the end is safe), and anything the JS thread reads from it is copied at construction (`isHlsStreaming_`).

A source only advances its state machine while it is being pulled. Once disconnected (no processable consumer) it is skipped by `iter()`, so a stop frame that has not rendered yet would never be observed and the node would stay PLAYING, never fire `ended` and never satisfy `canBeDestructed()` — the graph then keeps it forever (stretcher queues, params, scratch buffers). `GraphObject::advanceWithoutRender(currentSampleFrame)` closes that gap: `Graph::advanceUnpulledNodes` calls it each quantum for every node left out of the processable set, and `AudioScheduledSourceNode` overrides it to finish once the stop frame is strictly before the quantum (same transition as the render path's "first silent quantum" branch; Chromium does the same in `AudioScheduledSourceHandler::HandleStoppableSourceNode`). Keep the render path authoritative: the graph never calls this hook on a pulled node. The one caller besides the graph is `AudioBufferBaseSourceNode::processNode`, for a pulled source with nothing to render (empty queue): it returns before `updatePlaybackInfo`, so without the call a stop time would never be reached. A disconnected source that was never stopped still has no stop frame and stays alive until `stop()` or the JS wrapper dies.

Pitfalls:

- `start(double)` in this base class is a separate overload from `AudioBufferSourceNode::start(when, offset, duration)`. Calling `node->start(when)` on an ABSN skips the derived logic; the HostObject always passes three arguments, and so must tests.
- `stop()` on a `FINISHED` node is ignored; JS does not guard a repeated `stop()`. Until the node has finished, a later `stop()` replaces the stop time (spec: the last call applies).
- `AudioFileSourceNode` seeks are asynchronous: `seekToTime` only posts the request, and the audio thread may touch the `DecodedFrameReader` again only once `isSeekPending()` clears. Drop reader state then, and only if `SeekDecoderDaemon::takeLandedSeek()` says the seek succeeded, so a rejected seek keeps playing from where it was. Every decoder backend's `seekToTime` must reject a non-finite target before it clamps: `std::clamp` passes NaN through, and the decoder then seeks to a garbage frame.
- `AudioBufferBaseSourceNode::processNode` is `final` and returns early on `isEmpty()`. Whether a started-but-empty source ends there (`ended` fires) is `endsWhenStartedEmpty()`: the base default is true (spec: a null buffer forces `stop = currentTime`); `AudioBufferQueueSourceNode` overrides it to false because an empty queue is waiting for the next enqueue. The check runs per quantum on the audio thread on purpose, because the buffer setter legitimately acquires content assigned after `start()` but before the first render.

---

## processNode() Signature

```cpp
protected:
  /// @note Audio Thread only
  virtual void processNode(const RenderQuantum &quantum) = 0;
```

- `audioBuffer_` — already contains the mixed input from all connected input nodes. Modify it in place.
- `quantum` — a `RenderQuantum` (`core/utils/RenderQuantum.h`), the only thing a render hook is handed: `startFrame` and `startTime` are the context clock (its `currentTime` during this quantum) and `frames` is the number of samples per channel to produce, at most `RENDER_QUANTUM_SIZE`. `BaseAudioContext::processGraph` builds one value and hands the same one to every node, then advances the clock. The struct holds per-quantum data only: anything long-lived a node needs while rendering is a member it took at construction (its sample rate, its `EventCaller`s). The one exception is `disposer`, the graph's disposer, which outlives every node: render code frees through it rather than keeping its own reference. Render code never sees the context, so it cannot call what is wrong on the audio thread (`getGraph()`, `scheduleAudioEvent`, `getBasicWaveForm`).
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
  void processNode(const RenderQuantum &quantum) override;
};
```

In `AudioParam.h` the pattern is:

```cpp
/// @note JS Thread only
[[nodiscard]] inline float getValue() const noexcept { ... }
void setValue(float value);
void setValueAtTime(float value, double startTime);

/// Audio-Thread only methods (idempotent per quantum — see below)
std::shared_ptr<DSPAudioBuffer> processARateParam(const RenderQuantum &quantum);
float processKRateParam(const RenderQuantum &quantum); // k-rate is quantum-wide
```

---

## AudioParam — Automatable Parameters

Every automatable property (frequency, gain, detune, Q, etc.) is an `AudioParam`.

```cpp
gainParam_ = std::make_shared<AudioParam>(
    defaultValue,
    minValue,
    maxValue,
    context->getSampleRate()
);
```

### A-rate vs K-rate

- **A-rate (audio-rate)**: one value per sample — use when the parameter can change significantly within a render quantum (e.g. frequency modulation)

  ```cpp
  // Call processARateParam() for per-sample values — returns AudioBuffer, no allocation
  auto gainValues = gainParam_->processARateParam(quantum);
  float *values = gainValues->getChannel(0)->getData();
  // values[i] is the gain for frame i
  ```

- **K-rate (control-rate)**: one value per render quantum — use when the parameter changes slowly
  ```cpp
  // Call processKRateParam() for a single quantum-wide value
  float gain = gainParam_->processKRateParam(quantum);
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

`processKRateParam(quantum)` / `processARateParam(quantum)` are **idempotent**: a repeat
call for the same quantum returns the cached result and does **not** re-consume modulation.
This is why a composite and a node can both read the same child param in one quantum. The cache
key is the quantum's `startFrame` (plus `frames` for a-rate), an integer, so a param evaluates
k-rate automation at `quantum.startTime` and a-rate automation at the time of each frame from
`startFrame` on. Consequently, a unit test that re-processes the same node must hand it a
later quantum (`test::quantumAt(time, sampleRate, frames)` or, after rendering through a
context, `test::nextQuantumOf(*context, frames)`, both in `test/src/RenderQuantumTestUtils.h`).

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
   - Take `float sampleRate` instead of the context when the sample rate is all the constructor reads (every effect, analysis and destination node); only scheduled sources, which also need the event registry, producer or disposer, take `const std::shared_ptr<BaseAudioContext> &`
   - Call `AudioNode(sampleRate, options)` base constructor with correct `numberOfInputs`, `numberOfOutputs`
   - Create all `AudioParam` instances with correct default/min/max values from the Web Audio spec
   - Preallocate any DSP state buffers (IIR delay lines, ring buffers, etc.)
   - Do NOT call anything on the context in `processNode()` that could block

4. **processNode(const RenderQuantum &quantum)** (runs on audio thread)
   - `quantum` carries the context clock and the frame count (see "processNode() Signature"). Nothing inside the engine owns or stores the context (see `thread-safety-itc`, Driver synchronization), and no render hook receives it; a node that needs something from it takes that as a constructor argument. Audio events get the context as their `BaseAudioContext &` argument and hand a node method only the part it needs: the disposer (`*context.getDisposer()`) to a setter that replaces heap-owning state, the current time to a method that compares against "now" (`resume(when, context.getCurrentTime())`)
   - Use `quantum.startTime` / `quantum.startFrame` for timing; `getSampleRate()` is the node's copy of the context's sample rate
   - `AudioNode.h` and `AudioParam.h` do not include `BaseAudioContext.h`: a `.cpp` (node or HostObject) that calls anything on the context, typically a source's constructor, includes `<audioapi/core/BaseAudioContext.h>` itself. The C++ test binary does not compile the node HostObjects, so a missing include there shows up only in a native build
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
