---
name: thread-safety-itc
description: >
  Audio thread safety rules and inter-thread communication (ITC) in react-native-audio-api: the
  JS / audio / worker thread model, CrossThreadEventScheduler for JS→audio work, EventCaller and
  IAudioEventHandlerRegistry for audio→JS events, shadow state vs atomics, TaskOffloader and
  SerialTaskExecutor for off-thread work, SpscChannel. Use when implementing cross-thread data flow,
  adding audio events, debugging thread-safety crashes or data races, or choosing an ITC primitive.
  Trigger phrases: "lock-free", "SPSC", "thread safety", "ITC", "cross-thread", "audio thread race",
  "scheduleAudioEvent", "dispatchEvent", "TaskOffloader", "off-thread", "SpscChannel",
  "CrossThreadEventScheduler", "shadow state", "atomic".
---

# Thread safety and ITC

Three threads touch engine state: the JS thread (HostObjects), the audio thread (render callback,
~3 ms per 128-frame quantum at 44.1 kHz) and workers (decoding, file I/O, offloaded tasks).
Read the primitive's header before using it; this file lists only what the headers don't say.

## Audio-thread contract

`processNode()` and everything it calls must not allocate, lock, block, throw or call into JS.
DEBUG builds count allocations inside `AudioThreadGuard::Scope` (`utils/AudioThreadGuard.h`).

- Copying a `shared_ptr` in the hot path is an atomic refcount bump: capture it before rendering.
- Don't lock graph factory methods. On iOS, keep the AudioEngine mutex on recorder / session /
  interruption entry points.

## Choosing a primitive

| Need | Use |
| --- | --- |
| JS sets a property the audio thread reads | shadow state in the HostObject + `BaseAudioContext::scheduleAudioEvent` |
| Audio thread writes a primitive JS reads | `std::atomic` on the node |
| Audio thread publishes a struct JS reads | `utils/TripleBuffer.hpp` |
| Audio thread → JS event | `events/EventCaller.hpp` (`dispatchFromAudioThread` / `dispatchEmptyFromAudioThread`) |
| Event at a future audio time | `EventCaller::deferEmpty` + `events/DeferredEventQueue.hpp`, never a timer thread |
| Heavy work off the audio thread | `utils/TaskOffloader.hpp`; one serial lane per engine object: `utils/SerialTaskExecutor.hpp` |
| Raw SPSC queue | `utils/SpscChannel.hpp`, only when none of the above fits |

- Setters apply a few quanta later. Never assume immediate consistency in `processNode`.
- Getters must not read node fields the audio thread writes; setters must not call node methods
  directly. Use the shadow copy, or an atomic.
- A `CrossThreadEventScheduler` lambda's captures must fit `FatFunction<72>`; derive large state
  on the audio thread instead of capturing it.
- `scheduleAudioEvent` takes `driverMutex_` and runs the event inline when the driver is stopped:
  calling it from inside an event deadlocks.

## Events (audio → JS)

- `dispatchEvent` is not audio-safe: it takes a shared producer token behind a mutex and may
  allocate. Never use implicit per-thread moodycamel producers either: with TLS off on iOS/ARM
  they strand blocks until the 256-slot queue stops accepting events (RNAA-586).
- A finished context must `release()` its producer under `driverMutex_` once quiesced; only a
  destroyed token returns its blocks.
- Don't inherit `EventCaller` on several bases of one node; hold callers as members.
- A `jsi::Function` must not outlive its runtime: release JS handlers on the JS thread (HostObject
  destructor / `invalidate()`), never in a C++ destructor.
- Async results that can be superseded (artwork loads, reroutes) carry a generation counter,
  bumped per request and on hide/stop; stale results are dropped.

## Pitfalls that each cost a debugging session

- Graph events (`core/utils/graph/`) must not read `HostGraph` adjacency: the JS thread mutates
  it under `nodesMutex_`.
- Convolver prefetch: the deadline is audio time; a worker gets real time only if a host callback
  boundary falls in between. Matching `readyState` exactly is safe because blocks are reused only
  after block + 3; the remaining race on the tail delay line is formally UB and accepted.
- Output timestamps: the audio thread only publishes an `OutputAnchor` (`core/AudioPlayer.h`)
  through a `TripleBuffer`; JS adds latency. On iOS the host time must stay on mach uptime, never
  `steady_clock` (RN's `performance.now()` is mach uptime).
- Graph producer self-drain: enable it only while no consumer runs, disable before starting one,
  re-enable after a failed start; `selfDrainMutex_` exists because JS and GC threads both drain.
- Recorder file writer: `isFileOpen_` cannot keep a writer out of a freed pool. Only the effects
  worker writes under `consumersMutex_`; close paths move `file_` out first; `~AudioRecorder`
  disarms the gate first.
- Android recorder: Oboe holds `shared_from_this` for the stream's lifetime, so `close()` on every
  stop, failed start and reroute; `onErrorAfterClose` takes `shared_from_this` first. Oboe can
  reuse a closed stream's address.
- iOS recorder: the input notification fires outside `_engineLock`; the input's own engine calls
  must use the non-notifying `startInputIfNecessary:` / `resumeInput:` or they deadlock on
  `controlMutex_` (#1294).
- `isDriverRunning()` locks `streamMutex_` on Android: never call it from the audio thread.
