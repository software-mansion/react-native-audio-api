---
name: thread-safety-itc
description: >
  Audio-thread safety and inter-thread communication (ITC) in the react-native-audio-api C++
  engine: which primitive carries work between the JS, audio and worker threads (scheduleAudioEvent
  / CrossThreadEventScheduler for JS→audio, EventCaller for audio→JS events, TaskOffloader and
  SerialTaskExecutor for off-thread work, SpscChannel) and the locking and lifetime traps around
  them. Use when implementing cross-thread data flow, adding an audio event, choosing an ITC
  primitive, or debugging data races, deadlocks or audio-thread crashes. Trigger phrases:
  "thread safety", "ITC", "cross-thread", "audio thread race", "scheduleAudioEvent",
  "dispatchEvent", "TaskOffloader", "SPSC", "SpscChannel", "CrossThreadEventScheduler".
---

# Thread safety and ITC

## Audio thread

- Besides the CLAUDE.md rule, `processNode()` must not throw.
- `AudioThreadGuard::Scope` (`utils/AudioThreadGuard.h`) counts allocations. DEBUG `processGraph`
  arms it but reports nothing; C++ tests assert on the count.
- `isDriverRunning()` locks `streamMutex_` on Android: never call it from the audio thread.

## Choosing a primitive

| Need | Use |
| --- | --- |
| Property state shared by JS and the audio thread | the table in `host-objects` |
| Audio thread → JS event | `events/EventCaller.hpp`: `dispatchFromAudioThread` / `dispatchEmptyFromAudioThread`; plain `dispatch` locks |
| Event at a future audio time | keep the emitting node alive until the render clock reaches the due time (see `AudioScheduledSourceNode` stop-before-start); never a timer thread or a fixed-size deferred queue |
| Heavy work off the audio thread | `utils/TaskOffloader.hpp`; one serial lane per engine object: `utils/SerialTaskExecutor.hpp` |
| Raw SPSC queue | `utils/SpscChannel.hpp`, only when none of the above fits |

- A `scheduleAudioEvent` lambda's captures must fit `FatFunction<72>`; derive large state on the
  audio thread instead of capturing it.
- `scheduleAudioEvent` takes `driverMutex_` and runs the event inline when the driver is stopped:
  calling it from inside an event deadlocks.

## Events (audio → JS)

- A finished context must `release()` its `AudioEventProducer` under `driverMutex_` once quiesced:
  only a released token returns its queue blocks, and nodes keep the producer alive.
- A `jsi::Function` must not outlive its runtime: release JS handlers from the HostObject
  destructor or `invalidate()`; never leave it to the engine object's destructor.

## Pitfalls

- Graph events (`core/utils/graph/`) must not read `HostGraph` adjacency: the JS thread mutates
  it under `nodesMutex_`.
- Convolver tail prefetch (`dsp/Convolver.h`): the deadline is audio time, so a worker gets real
  time only if a host callback boundary falls before it. The unlocked read of the tail delay line
  is formally a race, and accepted.
