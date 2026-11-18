---
name: thread-safety-itc
description: >
  Audio thread safety rules, lock-free inter-thread communication patterns, and the audio event
  system in react-native-audio-api. Covers the three-thread model (JS / audio / worker),
  CrossThreadEventScheduler for JS→audio scheduling, IAudioEventHandlerRegistry for audio→JS events,
  AudioGraphManager for graph mutations, shadow state vs atomics decision table, TaskOffloader for
  off-thread work, and SpscChannel low-level API. Use when implementing cross-thread data flow,
  adding audio events, debugging thread-safety crashes or data races, or deciding which ITC
  primitive to use.
  Trigger phrases: "lock-free", "SPSC", "thread safety", "ITC", "cross-thread", "audio thread race",
  "scheduleAudioEvent", "invokeHandlerWithEventBody", "TaskOffloader", "off-thread",
  "SpscChannel", "CrossThreadEventScheduler", "shadow state", "atomic".
---

# Skill: Thread Safety & Inter-Thread Communication

Three threads interact in this codebase. Every line of code that crosses a thread boundary must use the correct primitive or it is a bug.

**When in doubt about which ITC primitive to use → go to the Decision Table below first.**

---

## The Three Threads

| Thread                 | Alias          | Runs                                                         |
| ---------------------- | -------------- | ------------------------------------------------------------ |
| React Native JS thread | "JS thread"    | User code, HostObject methods, `scheduleAudioEvent` calls    |
| Audio thread           | "audio thread" | `processNode()` — driven by Oboe (Android) / CoreAudio (iOS) |
| Worker threads         | "off-thread"   | FFmpeg decoding, file I/O, `TaskOffloader` tasks             |

**Audio thread is real-time.** It has a hard deadline (~3ms at 44100 Hz, 128 frames). Missing it causes audible glitches.

---

## Audio Thread Contract

`processNode()` **MUST NOT**:

- Allocate or free memory (`new`, `delete`, `malloc`, `free`, any `push_back` that grows)
- Acquire any mutex (`std::mutex`, `std::lock_guard`, `std::unique_lock`)
- Make blocking syscalls (file I/O, socket I/O, `sleep`, `wait`)
- Call into JavaScript (no JSI calls, no `callInvoker_->invokeSync()`)
- Throw exceptions

**Preallocate everything in the constructor (JS thread).** The audio thread only uses what was already allocated.

---

## JS → Audio: `CrossThreadEventScheduler`

The standard way to send property updates from JS to the audio thread.

```cpp
// JS thread (HostObject setter):
auto oscillatorNode = std::static_pointer_cast<OscillatorNode>(node_);
auto event = [oscillatorNode, type](BaseAudioContext &) {
  oscillatorNode->setType(type);   // runs on audio thread
};
oscillatorNode->scheduleAudioEvent(std::move(event));
```

`scheduleAudioEvent()` is defined on `AudioNode`. It enqueues a lambda into the node's `CrossThreadEventScheduler<BaseAudioContext>`. The audio thread drains the queue at the start of each render cycle.

**Never assume immediate consistency** — by the time the audio thread processes the event, several render quanta may have passed.

---

## Audio → JS: `IAudioEventHandlerRegistry` and `EventCaller`

Send events from the audio thread back to JS (e.g. `ended`, `loopEnded`, `positionChanged`).

**Prefer `EventCaller<AudioEvent::X>`** — a small RAII helper templated on the event type. `dispatch()` requires a payload matching `EventPayloadFor<AudioEvent::X, Payload>` (see `AudioEventPayloadMapping.hpp`).

```cpp
// Node member (composition — one EventCaller per event)
EventCaller<AudioEvent::ENDED> onEndedEvent_{context->getAudioEventHandlerRegistry()};

// JS thread: HostObject setter forwards to a named method
void assignOnEndedCallbackId(uint64_t id) { onEndedEvent_.assignCallbackId(id); }

// Audio thread: fire when playback ends (EmptyPayload only for ENDED)
onEndedEvent_.dispatchEmpty();

// With typed payload — compile error if payload does not match the event
errorEvent_.dispatch(StringPayload{.name = "message", .reason = message});
positionChangedEvent_.dispatch(DoubleValuePayload{.value = position});
```

Throttled events (e.g. `positionChanged`) use `PositionChangedDispatcher`, which **contains** an `EventCaller` plus interval/flush logic — still composition, not node inheritance from `EventCaller`.

**Unregister lifecycle:**

- `EventCaller::~EventCaller()` unregisters if `callbackId != 0` when the node is destroyed
- `assignCallbackId(0)` unregisters when JS sets `onX = null`
- **HostObject destructor must call `assignOnXCallbackId(0)`** for every event wired on that node — the C++ node can outlive the HostObject, and the registry JSI function may be invalid after GC
- Clear callbacks in the **most-derived HostObject first** (each layer clears its own events; base destructors run afterward and clear parent events)
- Do **not** inherit `EventCaller` on multiple node bases (ambiguous API); add member `EventCaller` fields per event instead

**Time-delayed dispatch outside the node's lifetime** (e.g. firing `ended` at a context time the render path will not reach for this node): use `EventCaller::deferEmpty(context->getDeferredEvents(), dueTime)`. The context keeps a preallocated `DeferredEventQueue` drained each quantum in `processAudioEvents()`; the context clock is the timer (suspend pauses it, offline fires at render speed) and the context holds no node reference. Never use a detached timer thread for this — spawning a thread from an audio-event body runs on the audio thread (allocation + syscalls), and every capture choice has been a real bug in `AudioScheduledSourceNode::stop()`: raw `this` was a use-after-free, `weak_from_this().lock()` ran the node destructor on the timer thread (bypassing the graph's disposal path), and `std::move`-ing the `EventCaller` member raced the JS/GC-thread `assignCallbackId` paths (the registry `shared_ptr` inside `EventCaller` is only safe for concurrent access while it is never mutated — which is why `EventCaller` is non-movable).

Low-level registry API (used internally by `EventCaller`):

```cpp
audioEventHandlerRegistry_->dispatchEvent(AudioEvent::ENDED, callbackId, AudioEventPayload{...});
```

Both paths enqueue into one preallocated moodycamel queue that the registry's worker drains to `callInvoker_->invokeAsync()`:

- **`dispatchEvent` is NOT audio-thread safe**: every non-audio thread shares one `ProducerToken` behind a mutex and `enqueue` may allocate. Never route it through moodycamel's implicit per-thread producers: thread-local support is off on iOS and ARM, so an exited thread's implicit producer strands its partly used block forever (RNAA-586).
- **Audio thread → `dispatchEventFromAudioThread(producer, …)`** with the context's own `AudioEventProducer` (`EventCaller(registry, context->getAudioEventProducer())`). `try_enqueue` never allocates, so it fails silently once the preallocated blocks run out. A token is single-producer: never share one across contexts.
- **A finished context must `release()` its producer** (`AudioContext::close`, end of offline rendering), under `driverMutex_` once rendering is quiesced. Nodes keep the producer alive long after, and only a destroyed token returns its blocks for the next context to reuse.

---

## Graph Mutations: `AudioGraphManager`

Connect/disconnect operations queue via `AudioGraphManager` (its own internal SPSC channel). The audio thread calls `graphManager_->preProcessGraph()` before each render pass to apply pending changes.

Do not call `AudioGraphManager` directly — go through `AudioNode::connect()` / `disconnect()`.

### Processable state is audio-thread-only

Per-quantum processable state (`ALWAYS_`/`CONDITIONAL_`/`NOT_PROCESSABLE`) is derived exclusively on the audio thread by `AudioGraph::settleProcessableState()` (a seed-driven dependency pull run inside `Graph::process()`), using only audio-thread-owned data: the node array and `InputPool` input lists.

**Pitfall (fixed):** earlier, `HostGraph` AGEvents (`addEdge`/`removeEdge`/`removeAllEdges`) walked `HostGraph::HostVertex::{inputs,outputs}` on the audio thread to mark processable state incrementally. Those vectors mutate on the JS thread under `nodesMutex_` — a cross-thread race. AGEvents must never read HostGraph adjacency for processable state; they only mirror structural edges onto the audio graph, plus values the host computed before sending (channel negotiations, `breaksCycle_` updates).

---

## Decision Table

| Scenario                                                            | Correct pattern                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        |
| ------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| JS sets a property → audio thread reads it                          | Shadow state in HostObject + `scheduleAudioEvent`                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      |
| Audio thread fires an event → JS callback                           | `EventCaller::dispatch()` / `dispatchEmpty()`                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          |
| JS connects/disconnects nodes                                       | `AudioNode::connect()` → `AudioGraphManager`                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           |
| Property written by audio thread, JS reads it                       | `std::atomic<T>` on C++ node; getter reads directly                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    |
| Non-primitive, can be written by audio thread                       | Triple buffer (see `AnalyserNode` for reference)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       |
| CPU-heavy work, must not block JS or audio                          | `TaskOffloader` on a dedicated worker thread                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           |
| Context lifecycle (`resume`/`suspend`/`close`/offline start)        | `createAsyncPromise` on the HostObject's serial `PromiseVendor` → `BaseAudioContext::runLifecycleOperation` (body under `driverMutex_`)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                |
| Platform code must reach the live recorder without going through JS | Process-global session manager (`RecordingSessionManager::global()` — leaf `std::mutex` + `weak_ptr`), plus `ActiveRecorderHandle::global()`, which holds that manager (composition, not inheritance) and acts on its occupant. Keep their APIs apart: session-wise calls (`isRecordingOngoing` included, answered from the claim without calling the recorder) on the manager, recorder-wise ones on the handle; `occupant()` is private, with the handle as its only friend. Recorders report to the injected manager: `claim` in `start()` and `release` in `endSession()`, both under `controlMutex_` (lock order: recorder, then manager; the manager never calls a recorder while locked, and never drops a recorder `shared_ptr` under its mutex, because as the last owner it would run the recorder's destructor, which releases, there: it compares the slot by owner — `owner_before` — and `occupant()` hands its locked copy out of the lock), `saveRecording(session, …)` after a stop's file closes, ignoring an older session's late recording. The handle's forwards (`stopAndReturnInfo` / `stopAndReturnState` / `pause` / `resume` / `rerouteInput` / `currentState`) take `occupant()` and call it unlocked. Android: static-JNI `NativeRecorderControl` (no HybridData). iOS: `AudioAPIModule.setAudioSessionActivity(false)` calls `stopAndReturnInfo()` before deactivating the session. HostObject `start` / `stop` / `pause` / `resume` call their own recorder; only native code without a recorder goes through the handle. Each test makes one manager of its own (`std::make_shared<RecordingSessionManager>()`, wrapped in an `ActiveRecorderHandle` for the forwards) and shares it among all its recorders, so the ones that must contend for the session do; never `global()`, which would leak claims and kept recordings between tests. Android blocking calls run on a Kotlin executor (`goAsync()` in receivers), never a detached `std::thread` |

---

**Recorder control lane.** `PromiseVendor` takes an `ITaskExecutor` (`utils/ITaskExecutor.h`): the default is `PooledTaskExecutor` (the 4-worker `ThreadPool`, round-robin, no ordering), and `AudioRecorderHostObject` and `BaseAudioContextHostObject` pass a `SerialTaskExecutor` (`utils/SerialTaskExecutor.hpp`, one `TaskOffloader` worker over an SPSC queue — not a 1-thread `ThreadPool`, which would still spawn a load balancer), so `start`, `stop`, `pause`, `resume` and `disableFileOutput` run strictly in the order JS called them even when the caller never awaits — with the old 4-worker pool, `start(); stop()` round-robined onto two workers and could stop before starting. Only the methods that block (stream open/close, `AVAudioEngine` start, file-writer join) live on the lane; `enableFileOutput`, `connect` / `disconnect`, `setOnAudioReady` and the error-callback setters stay synchronous on the JS thread and are excluded against lane work by `AudioRecorder::controlMutex_` (`connect` and `setOnAudioReady` become `AudioRecorder::addOutput` / `removeOutput` in the HostObject). In `RecorderOutputs` every output, the file writer included, is a `RecorderOutput` that only the effects worker and control calls touch, under `outputsMutex_` — the audio thread only copies into a pool slot and sends it (no lock). The recorder calls `RecorderOutputs` only under `controlMutex_`, which is what serializes its control calls. `getCurrentDuration` reads the session's `recordedSeconds` atomic, which the audio thread adds to in `onInputFrames()` and `endSession()` resets with the gate disarmed, so it takes no lock and works without file output. The recorder HostObject owns the lane (`lifecycleLane_`, an `ITaskExecutor`) and hands it to its `PromiseVendor`; its destructor queues the stop on the lane directly rather than calling it, so a start still waiting on the lane cannot outlive it. `lifecycleLane_` is declared after `audioRecorder_` and `TaskOffloader::shutdown()` drains the queue before joining. The vendor itself only ever runs promise bodies.

## Off-Thread Work: `TaskOffloader`

For work that would block both the JS thread and the audio thread (decoding, file writing):

```cpp
TaskOffloader<MyWorkItem> offloader([](MyWorkItem item) {
  // runs on dedicated worker thread — allocs OK, blocking I/O OK
  item.process();
});
offloader.scheduleTask(std::move(workItem));
```

See the `utilities` skill for full API.

**Pitfall — file writer / recorder shutdown:** `TaskOffloader::shutdown()` drains the SPSC queue before joining the worker, and it drains by _running the task_ for each pending item. So drain **while the file still counts as open**. `runWriterTask()` gates its encode on `isFileOpen_`, so clearing that flag first makes every drained buffer take the false branch and be dropped, costing a rotated or closed M4A segment seconds of buffered audio. `finishCurrentFile()` therefore stops its `AudioBufferOffloader` (`worker_.stop()`) first and clears the flag after, not the other way round.

That flag is **not** what keeps a writer out of the pool being freed, and it cannot be: `write()` reads it and then pushes into the pool, so no ordering of those two lines closes the window between the two steps. The caller closes it. Only the effects worker writes to the writer, under `RecorderOutputs::outputsMutex_`, and every close path moves the writer out of `file_` under that mutex first (`disableFile`, `detach`); a format change reprepares it in place after `reprepare()` has stopped the effects worker, with the `RecorderInputGate` disarmed. That includes `~AudioRecorder`, which disarms the gate as its first statement, whatever the phase, so the raw recorder pointer the gate's sink captures is never followed during teardown; it then calls `stop()`, which closes the input and only then detaches under the mutexes. Keep that disarm first: the platform input outlives the recorder and keeps calling the gate (`DestroyingARecorderWhileItsInputDeliversIsSafe`, run under ASan/TSan). A writer driven without that discipline would need a guard of its own.

**Android ownership cycle.** `AndroidRecorderInput::openStream()` hands Oboe `shared_from_this()` as data and error callback, and Oboe keeps that `shared_ptr` for the lifetime of the stream _object_ (`AudioStreamBase::mSharedDataCallback`), not just while the stream is open. So an open input owns itself through `stream_` until `close()` resets it. `AudioRecorder` calls `close()` on every stop, failed start and reroute (`endSession()`, `reopenInput()`), and `~AudioRecorder` calls `stop()`, so the cycle never outlives a session. `onErrorAfterClose` still takes `shared_from_this()` first: the reroute it triggers destroys the stream, and a failed reroute stops the session, which can drop the recorder's reference to the input.

Never hold a lock the worker takes while joining it: `finishCurrentFile()` drains and joins, and only then takes `fileMutex_` to retire the encoder — otherwise the join deadlocks against whatever the worker is doing under that lock.

**iOS: the input notification runs outside the engine lock.** `AudioEngine` collects the recorder's `onInputNotification` handler under `_engineLock` (`inputNotificationBlock:error:`) and calls it only after releasing the lock (interruption end, `restartAudioEngine`, `startIfNecessary:` after it rebuilds the graph, and `RecoveryFailed` when a restart gives up), because the handler calls back into the engine. `IOSRecorderInput` forwards `HardwareChanged` as `RecorderInputEvents::formatChanged()` and `RecoveryFailed` as `failed()`; both take `AudioRecorder::controlMutex_`. The input's own engine calls run while the recorder holds that mutex, so they must never notify it: `IOSRecorderInput` starts the engine with `startInputIfNecessary:` (in `open()` and `start()`), and `resumeInput:` uses it too; both skip the `HardwareChanged` that `startIfNecessary:` sends after a rebuild, and the recorder reads `getCurrentFormat()` right after the call instead. `startIfNecessary:` keeps notifying for players and engine-driven restarts, before the engine starts, so the outputs match the new format before the first render. An engine call the input makes that could notify needs such a non-notifying variant; forwarding from it would deadlock on `controlMutex_`. A notification that arrives after the session ended carries a stale input generation and is dropped by the recorder. Re-arming after `resume()` is the recorder's (`setSessionState()`, or `repointOutputsAt()` restoring the gate after a format change), not the handler's (issue #1294).

**Pattern — reacting to audio without blocking on it.** When a decision depends on data the audio thread produced but costs blocking work to make (rotating a recording once its file outgrows a cap), do not make it in `writeAudioData()`. Measuring a file can be a `stat`, and acting on it closes and opens an encoder — both forbidden on the audio thread. `AudioFileWriter` makes that decision **on its own worker thread**, in the task that just encoded a buffer (`rotateIfFileOutgrowsCap()`), and only when the file properties carry a non-zero `rotateIntervalBytes`, so a session that never rotates never pays for the `stat`. One mutex (`fileMutex_`) guards the open `RecordingFile` (encoder, path, and the frames it holds — a plain counter, since only the worker encodes and only under this lock) together with the session bookkeeping the rotation advances (file count, finished-file totals); the JS thread reads those under the same lock. `RecordingFile` itself is not thread-safe; rotation is swapping one for the next. The same lock guards the session's file list, which `closeFile()` hands back after joining the worker, so the recorder needs no lock or callback of its own to learn which files a rotation produced. Anything that reaches back out of the writer — the error event — is invoked **after** that lock is released, so a handler may call straight back in (`getFilePath()`) without re-entering a non-recursive mutex. The join-versus-lock ordering is the shutdown pitfall above: `finishCurrentFile()` stops the worker first, then takes the lock to retire the encoder.

Swapping the output file must not restart the worker: a rotation exchanges the encoder underneath the live offloader, so a rotating recording costs one thread per file open, not one per segment. Only `reprepareStreamFormat()` (a stream-format change) stops the worker, because the buffer pool is sized from the format. It does **not** swap the file: the file's settings come from the file properties, not the input, so the same encoder is pointed at the new input through `AudioEncoder::changeInputFormat()`, whose protected `reprepareInput` hook only iOS overrides (`IOSEncoder::reprepareInput` rebuilds the `AVAudioConverter`; Android's stream keeps its format, so `AudioEncoder` has no such virtual). Joining the worker first is what makes the in-place switch safe: no `encode()` is in flight when the converter is replaced. Duration bookkeeping needs care here, since `framesWritten_` counts in the current stream rate: the earlier formats' share is folded into `currentFileEarlierFormatsDurationSec_`, which the encoder's whole-file report on close must not double count.

**Test seam — inject, do not derive.** `resolveOsFilePath` and `createOsEncoder` both fail in the desktop test build, so a real writer cannot open a file there. Those steps are bundled into a `PlatformFileBackend` struct of `std::function`s (output spec, path, encoder). The writer borrows it by `const &` — the constructor overload taking a temporary is deleted, so it cannot dangle — and defaults to `osFileBackend()`, one static instance shared by every writer. The test fixture owns a backend returning bare file names and a fake `AudioEncoder`, declared before the writer that borrows it; everything else — pool, worker, rotation, totals — runs for real, on a real `AudioFileWriter` rather than a subclass. For name-collision tests the fake backend prefixes a scratch directory, so `stat()` sees real files.

Prefer this shape over `protected virtual` hooks for a class the production code instantiates directly. Virtual hooks make the class polymorphic, which then forces a virtual destructor for anyone holding it by base pointer, and they let a test assert against a subclass instead of the real type. With injection the writer is `final` with a non-virtual destructor, and a misconstructed backend is the one thing to guard: calling an empty `std::function` throws, and on the worker thread that terminates, so `openEncoderForNextFile()` checks both slots and returns an error instead.

Tests stay deterministic by writing at most a pool's worth of buffers (32) per open and asserting only after `closeFile()`, which drains and joins the worker.

**Stopping a `TaskOffloader`:** the channel carries `std::optional<T>` and an empty one asks the worker to stop, so `T` needs no default value, no `operator==` and no reserved field value. Senders go through `TaskOffloader::send`; the raw channel sender is not exposed. `shutdown()` sends the stop message last, so every task queued before it runs first.

**Pitfall — a `jsi::Function` must not outlive its runtime (confirmed under ASan, 2026-11-18).** The event registry stores JS handlers as `shared_ptr<jsi::Function>`, and every `EventCaller` (in a recorder, a recorder output, a node) keeps the registry alive past the runtime. When an `EventCaller` is destroyed after a JS reload (`~EventCaller` → `unregisterHandler` → erase), destroying the `jsi::Function` crashes in `jsi::Pointer::~Pointer()` on `0xbebebebebebebebe`: Hermes freed the pointer value when it destroyed the runtime. Reproduced by dropping the last `AudioRecorder` reference on a native thread 2 s after its HostObject was finalized, with `onAudioReady` set. Release JS handlers on the JS thread while the runtime is alive (in the owning HostObject's destructor, or a registry invalidation); never rely on a C++ object's destructor to do it. `~AudioRecorderHostObject` does this (`clearOnErrorCallback()`, then `RecorderOutput::invalidate()` on each output it added; `AudioRecorderCallback` unregisters its handler there) before queuing its stop; the same repro then survived 2/2 reloads.

---

## Convolver tail prefetch: never `wait()` on the audio thread

`ConvolverNode` does not block on `ConvolverThreadPool`. `Convolver` (`dsp/Convolver.h`) is a two-stage partitioned convolver. The head, IR frames `[0, HEAD_FRAMES)` with `HEAD_FRAMES = 2 × TAIL_BLOCK_FRAMES`, runs in block-size partitions on the audio thread in `process()`. The tail, everything after, runs in `TAIL_BLOCK_FRAMES` (2048) partitions with its own FFT of twice that size. An IR of `HEAD_FRAMES` or fewer has no tail (`hasTail()` is false) and never touches the pool.

Tail block j is the convolution of the tail with input frames up to `(j + 1) × TAIL_BLOCK_FRAMES`, and it is played `HEAD_FRAMES` after the start of input block j. So it is first needed one tail block (≈43 ms at 48 kHz) after its input is complete, and that is the worker's deadline. On the quantum that completes a tail input block, `process()` runs the tail's forward FFT into the tail delay line and `ConvolverNode::scheduleTails()` hands `computeTail(*takeCompletedTailBlock())` to the pool: one task per convolver per tail block, not per quantum. A tail that is not published in time is computed inline when its first quantum comes up (the private `_tailMisses` counter, read in tests through `ConvolverInspector`), so a late worker costs CPU, never a stall or a glitch. `OfflineAudioContext` has no pool and always takes the inline path.

The deadline is audio time, not wall time. A worker only gets real time when a host callback boundary falls between the quantum that completes the block and the quantum that first plays it, which always holds for callbacks up to `TAIL_BLOCK_FRAMES` frames.

Rules that keep it lock-free:

- Tasks capture the `Convolver` by `shared_ptr` (never `this` / a node member), so a node released mid-flight cannot leave a dangling read (the second half of issue #1339).
- Only the audio thread writes input spectra (`_segments`, `_tailSegments`). Workers read `_tailSegments` and nothing of the head.
- Each of the `TAIL_SLOT_COUNT` (3) result slots has one atomic `state`: `readyState(block) = (block + 1) << 1`, plus `BUSY_BIT` while a worker writes. A worker claims with one `compare_exchange_strong` that succeeds only if the slot is neither busy nor owned by the same or a newer block, so a straggler or a duplicate task can never replace a newer block's frames. A slot holds time-domain frames, its own accumulator and its own `dsp::FFT` (an FFT object keeps scratch memory and cannot be shared between threads).
- `computeTail(block)` returns early unless `_tailBlocksRendered <= block < _tailBlocksCompleted`. The upper bound means a worker never publishes a block built from incomplete input; the lower bound drops work the audio thread already did inline.
- The audio thread uses a slot only on an exact `== readyState(block)` match (acquire) and then only copies from it. It never writes a slot outside `init`. The match proves the worker finished before the block was rendered; the next block that maps to the same slot is `block + 3`, whose input is not complete until after this block has been played, so no worker can be writing the frames being copied.
- The tail delay line has `_tailSegCount + SPARE_TAIL_SEGMENTS` (2) entries, so what the worker of `block` reads is first overwritten when the input of `block + 3` completes. A worker still reading by then races the audio thread's `doFFT` (formally UB, but the result belongs to an already rendered block and is never read). Known and accepted.
- The node hands tails over with `ThreadPool::trySchedule` (wait-free, `try_send` on the load-balancer queue). `schedule()` sends `WAIT_ON_FULL` and blocks the caller when the load-balancer queue (`CONVOLVER_THREAD_POOL_LOAD_BALANCER_QUEUE_SIZE`) is full, so it must never be called from the audio thread (in a device bench with starved workers the queue never actually filled — the balancer drains it in microseconds — but the contract matters more than the odds). A refused tail is just a miss: `process()` computes it inline.
- `ThreadPool::wait()` waits on `tasksScheduled` itself (atomic wait loop), not on a separate flag: a worker that finished batch N and was preempted before notifying could otherwise release the waiter of batch N+1 (issue #1339). Nothing on the audio thread should call `wait()` at all.

## Driver synchronization (layered model)

Control-plane synchronization uses two layers — both are non-recursive `std::mutex`, never held on the audio thread.

| Layer   | Location                                                                  | Protects                                                                                                                       |
| ------- | ------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------ |
| Context | `BaseAudioContext::driverMutex_` (`AudioContext` + `OfflineAudioContext`) | `start` / `resume` / `suspend` / `close` (live); `resume` / `suspend` / `startRendering` (offline) — JS thread vs promise-pool |
| Engine  | `AudioEngine` mutex (iOS only)                                            | Process-wide `AVAudioEngine` graph: attach/detach, engine start/stop, interruptions, recorder paths                            |

`createMediaElementSource()` and `isDriverRunning()` are JS-thread-only — do not take `driverMutex_`. `BaseAudioContext::getState()` reads the atomic control-thread state and, unless `CLOSED`, reports `SUSPENDED` when `isDriverRunning()` is false (`BaseAudioContext.cpp`); it must not acquire `driverMutex_`, so the player's `isRunning()` and latency getters are reached from the JS thread without it. The `AudioContext` constructor creates the player, so `audioPlayer_` is never null: a failed creation throws before `~AudioContext` can run (RNAA-608). The render callback holds a raw `this`, safe because the destructor stops the stream and waits for render quiescence first. Stream-failure callbacks (Android's detached Oboe error thread, iOS `AudioEngine` recovery) have no such wait, so they lock a `weak_ptr` that `tryStartDriver()` binds once with `AudioPlayer::bindContext` (once: rebinding would race a failed stream's late error thread). iOS builds its `onStreamFail` block at attach, copying that `weak_ptr`.

On Android, `AndroidAudioPlayer::onErrorAfterClose` also takes `driverMutex_` because Oboe error callbacks bypass `AudioContext`. `AndroidAudioPlayer` has a second, non-recursive `streamMutex_` that exists only for those unlocked JS-thread readers: every mutation of `mStream_` already runs under `driverMutex_` (promise worker or error thread). Lock order is `driverMutex_` → `streamMutex_`; public methods lock once and delegate to `Locked` internals (`openAudioStreamLocked`, `rebuildStreamLocked`, `startStreamLocked`, `cleanupLocked`, `isRunningLocked`), which must never call a public locking method. `onErrorAfterClose` releases `streamMutex_` before `context->onStreamFail()`, because that calls back into the public `stop()`.

**Live `AudioContext` render quiescence:** `currentRenders_` on `AudioContext` is incremented at the start of each platform I/O callback (`IOSAudioPlayer::deliverOutputBuffers` / `AndroidAudioPlayer::onAudioReady`) via a reference passed to the player's constructor, and decremented when the callback returns (RAII scope). `suspend()` and `close()` call `waitForRenderQuiescence()` (under `driverMutex_`) before `processAudioEvents()` / `cleanup()`. `NodeAudioPlayer` (WPT harness) receives the same reference but never opens a render scope.

**Player base class:** all three drivers (`AndroidAudioPlayer` on Android, `IOSAudioPlayer`, `NodeAudioPlayer` in `wpt_tests/src/`) derive from `AudioPlayer` (`common/cpp/audioapi/core/AudioPlayer.h`). It owns the shared driver state as protected members: `renderAudio_`, `renderBuffer_` (one render quantum; each platform allocates it, Android when the stream opens), `sampleRate_`, `currentRenders_`, `context_` (bound by `bindContext`), `driverMutex_`, and `isRunning_` (a `shared_ptr` so callbacks that outlive the player can still read it). It also takes one constructor signature for every platform. The `AudioContext` constructor calls `createPlatformAudioPlayer()` (declared in `AudioPlayer.h`, defined next to each subclass; the recorder has the matching `createPlatformRecorderInput()` in `IRecorderInput.h`) instead of including a platform header. Keep it that way: `IOSAudioPlayer.h` is Objective-C++ only, and a plain-C++ `.cpp` that includes it sees a different class definition (raw pointers instead of ARC `__strong` members), so any constructor or inline member emitted from that TU skips the retain and the native object is freed early. Render through `renderNormalizedQuantum()`, which keeps the output peak-limiting in the player so offline renders are never limited. `AudioPlayerTests.mm` (fabric-example XCTest) hand-copies `IOSAudioPlayer`'s member layout to reach its private members, so any change to `IOSAudioPlayer`'s data members or constructor must also be made there.

**Output timestamps (`getOutputTimestamp`):** the audio thread never asks the platform when a buffer will be heard — `AVAudioSession.outputLatency` is an Objective-C session call and Oboe's `getTimestamp` enters AAudio. Each platform callback only publishes an `OutputAnchor` (context frame of its first output sample, the callback's host time, and on Android the stream position of that sample) through the base class's `TripleBuffer`; the JS thread, its single reader, adds the latency or queries the device position in `getOutputPresentation()`, and `outputTimestampAt()` (`core/utils/OutputTimestamp.h`, pure and unit-tested) extrapolates that to now. The context frame comes from the player's own `renderedFrames_`, which equals the context's `currentSampleFrame_` only because the realtime context renders exclusively through `renderNormalizedQuantum()` — keep it that way. On iOS subtract `pendingSavedCount_`: a hardware buffer can start with the unplayed tail of the previous quantum. On Android the stream position is the player's own `streamFramesDelivered_`, not `getFramesWritten()`. On API 30 and lower Oboe's `QuirksManager` replaces `setFramesPerDataCallback` with its own `FixedBlockReader`, so one device write runs several 128-frame callbacks that all read the same `getFramesWritten()`, and the reader holds back part of a block for the next write. `getFramesWritten()` only re-aligns the counter when it jumps. `getOutputPresentation()` is pure virtual: a player that cannot tell overrides it to return `std::nullopt`, which the context reports as the spec's `{0, 0}`; the WPT `NodeAudioPlayer` returns its latest anchor, paced by its own render deadlines. Every player calls `markStarted()` before each start/resume (Android: in `startStreamLocked`): `publishOutputAnchor` tags anchors with that count and `latestOutputAnchor()` drops ones from an earlier run, so a resume reports `{0, 0}` until its first callback instead of extrapolating the pre-pause anchor across the pause (or, after an Android rebuild, a stream the new one does not continue). A time comparison would not do on iOS: CoreAudio's anchor host time is the buffer's future output time, so a pre-pause anchor can postdate a quick resume. Every presentation time is on the clock the player's `presentationClockNowNs()` reads, and that must be the clock the platform's JS runtime uses for `performance.now()`: `steady_clock` by default (Android), mach uptime on iOS (`IOSAudioPlayer` overrides it and publishes CoreAudio's `mHostTime` unconverted). Never move an iOS host time onto libc++ `steady_clock`: it counts device sleep, React Native's `performance.now()` does not, and the two differ by the total sleep since boot (measured 635 s on a simulator whose Mac had slept; a machine that never slept hides it).

**Graph producer self-drain:** `Graph::enableProducerSelfDrain()` makes producer threads drain the event channels themselves after each enqueue; `disableProducerSelfDrain()` hands consumption back to the audio/render thread. Both flush the channels internally (no separate `processEvents()` call needed) and serialize with in-flight drains via `selfDrainMutex_`, because two producers can drain concurrently: the JS thread (mutations) and the GC finalizer thread (`removeNode`, which self-drains after its Channel B orphan send — otherwise a finalizer burst with no consumer fills the bounded channel and blocks forever, e.g. at process exit). Enable only when there is no audio/render consumer (realtime: construction + after `suspend`/`close` quiescence; offline: before `startRendering` and after a scheduled suspend); disable _before_ starting the audio/render consumer; re-enable if start/resume fails.

**Context lifecycle promises:** HostObjects wrap JSI `Promise`s via `ContextPromiseResolver`
(`jsi/ContextPromiseResolver.hpp`). Lifecycle ops (`resume` / `suspend` / `close` / offline
start) are queued from the JS thread with `createAsyncPromise` on the context HostObject's
`PromiseVendor`, which is built on a `SerialTaskExecutor` (same lane shape as the recorder
above), so they run FIFO on one worker and never on the JS thread. The body calls
`BaseAudioContext::runLifecycleOperation`, which holds `driverMutex_` around the operation; the
operation then settles the promise on the CallInvoker through the resolver. Every queued task
captures the context `shared_ptr`, so a context cannot be destroyed while one of its lifecycle ops
is pending — that is what replaced the former in-context `pendingPromisesOffloader_` and the
"`joinPendingPromiseWorker()` first" destructor rule. A task's capture may be the context's last
owner, in which case `~AudioContext` / `~OfflineAudioContext` run on the lane thread, after the
operation has released `driverMutex_`. The
offline render thread is likewise owned (`renderThread_` + `stopRendering_` flag, joined in the
destructor, detach only when the last context reference drops on the render thread itself). There
is exactly one render thread per offline context: `startRendering` spawns it and a scheduled
suspend parks it on the `resumed_` condition variable (paired with `driverMutex_`) until
`resume()` or the destructor wakes it. `resume()` only stores its promise in `pendingResume_`; the
render thread resolves it after waking. Both the suspend and the resume promise are resolved by
the render thread under `driverMutex_`, which is what orders a suspend's `statechange` before the
answering resume's. `resultPromise_` owns the context for the whole render, so the render
thread can only become the last owner when it releases that promise as its final statement. When
the driver is stopped, `scheduleAudioEvent` still drains already-queued SPSC events then runs
the new event synchronously under `driverMutex_` (FIFO with prior messages). Control-message
bodies must not re-lock `driverMutex_` or `waitForRenderQuiescence()` while `currentRenders_ > 0`
(audio-callback self-deadlock). Apply the visible `state` attribute and settle the promise
together in the `ContextPromise` resolve task (CallInvoker), after driver work — so `.state`
still reads the prior value until settlement (needed when `resume()` then `suspend()` are issued
back-to-back).

**Context `statechange` event:** `BaseAudioContext::dispatchStateChange(state)` fires
`AudioEvent::STATE_CHANGE` (payload `{state: "..."}`), deduped against the last dispatched state so
the two paths that both reach RUNNING (implicit `tryStartDriver` from a source start, then the
`resume()` promise) emit once. Call it _after_ the `jsiPromise_->resolve(...)` enqueue in
`ContextPromiseResolver::settle` — the registry worker can only enqueue its own
`invokeAsync` later, so the event's JS task always lands behind the resolve task and its
microtasks (spec's promise-then-statechange order). Carry the state by value: `getState()` may
still report SUSPENDED until the driver settles. On the TS side the event handler is
notification-only — it must NOT write the `state` attribute; a rapid `resume()+suspend()` settles
both operations before either event arrives, and a handler write would roll the attribute back to
the stale event's value. The attribute is fully native: `BaseAudioContext::publishedState_` is read
by the JSI `state` getter and written by `setPublishedState()` **inside each promise's own
resolution lambda** (the callback passed to `jsiPromise->resolve`, which runs on the JS thread in
that promise's resolve task) — never from the worker/render thread directly, where a later
operation's write can land before an earlier operation's continuations read. The statechange event
must use `EventCaller::dispatchOnJSQueue` (registry `dispatchEventOnJSQueue`, straight
`invokeAsync`), NOT the worker-queue `dispatch`: FIFO placement right behind its own resolve task
makes the handler observe each intermediate state instead of only the final one. Do not dispatch
statechange from mid-lifecycle bodies (`tryStartDriver`) — that enqueues the event before the
resolve task, so the handler reads the pre-transition state; the resolver's dispatch covers the
implicit-start path because TS always issues `resume()` for it. Verified with WPT
`suspend-after-construct` (5/0) and a probe asserting `resume.then→running, event→running,
suspend.then→suspended, event→suspended`.

---

## Android Notification Subsystem: JS-Queue Confinement

Kotlin rather than C++, but the same discipline. `AudioAPIModule.showNotification` →
`MediaSessionManager` → `NotificationRegistry.showNotification` → `BaseNotification.show()`/`hide()`
runs entirely on the **JS thread**; nothing on that path hops threads. `MediaSessionCompat` adopts
the looper of whichever thread constructed it, so a session created in `initializeIfNeeded()` is
JS-thread-affine too.

Anything arriving asynchronously (artwork loads) must therefore be delivered back with
`reactContext.runOnJSQueueThread { ... }`, **not** `runOnUiQueueThread`. `runOnJSQueueThread` always
posts and never runs inline, so a callback cannot re-enter an update already in progress — which in
turn makes plain field assignment safe and removes any need for a lock.

Async results also need a **generation counter** (`PlaybackNotification.artworkGeneration`), bumped
on every new request and in `hide()`. Cancelling cannot recall a result that has already been posted
to the queue, so the callback compares the generation it captured and drops a stale one. Without it,
a superseded load overwrites newer artwork or repaints a dismissed notification.

---

## Common Mistakes

- **Hopping to the UI thread from a notification callback** — `MediaSessionCompat` is bound to the JS queue thread that built it; use `runOnJSQueueThread`. Two `setMetadata` writers on different threads each read-modify-write the session's metadata and clobber each other. Keep one writer that builds from the notification's own fields.
- **Reading `node_->field_` in a getter** when that field is written by the audio thread → use shadow state or atomics.
- **Calling `node_->method()` directly from a setter** → always schedule via `scheduleAudioEvent`.
- **Not clearing callback IDs in the HostObject destructor** → node keeps firing into a GC'd JSI function; call `assignOnXCallbackId(0)` from each event HostObject layer on teardown
- **`std::vector::push_back` in `processNode()`** → may allocate; preallocate in constructor.
- **`std::mutex` anywhere in `processNode()`** → deadlock risk and real-time violation.
- **Copying `shared_ptr` inside `processNode()`** — increments atomic refcount; capture before entering hot path.
- **Locking graph factory methods** — node factories and `createMediaElementSource()` are synchronous JS calls. Only lifecycle methods that touch the driver or offline render thread need `driverMutex_`.
- **Locking only `AudioContext`** — iOS recorder, session, and interruption paths mutate the shared `AVAudioEngine` outside `AudioContext`; keep the `AudioEngine` mutex on those entry points. Offline render uses the same `driverMutex_` on `BaseAudioContext`.
- **Duplicating recorder fan-out in platform code** — `AudioRecorder::onInputFrames(channels, channelCount, numFrames)` (`common/cpp/audioapi/core/inputs/`) is the single audio-thread fan-out to file writer, JS callback, and adapter node, using tryLock-and-drop per consumer. It is reachable only through a `RecorderInputGate::Pass`, which delivers to the `FatFunction` sink the recorder installs when it creates the gate. Every platform callback (`IOSRecorderInput`'s receiver block, `AndroidRecorderInput::onAudioReady`) takes `gate->enter()` as its first statement, returns at once when the pass is empty, turns the platform buffer into per-channel float32 pointers and calls `pass.deliver()` — adding per-consumer writes in the platform callback double-writes every buffer, and calling the recorder around the gate races its control paths. The pass counts the whole callback as in flight, so `disarmAndWait()` also waits for any conversion before delivery (Android deinterleaves into `planarInput_` using `channelCount_`), and a callback entering a disarmed gate touches nothing. That is what lets `open()` reallocate those members on a reroute while a stalled callback of the closed stream is still around; `gate_` itself is written only by the first `open()`, since the callback reads it before holding a pass. A callback stalled before it even entered holds no pass, so the drain cannot wait for it: it would be admitted once a reopen arms the gate again and deinterleave the closed stream's `audioData` with the new `channelCount_`. This is only theoretical (it needs Oboe to call a closed stream back after a full close and reopen) and is tracked in RNAA-588. Do not fix it by comparing `onAudioReady`'s `stream` pointer with the current one: Oboe does not keep a stream alive during a data callback, and after `close()` frees it the next stream often reuses its address, so the check passes in exactly that case. `AndroidRecorderInput::close()` leaves them in place instead of resetting them: Oboe documents that a data callback can still arrive shortly after a stop, even after `close()` (`AudioStream::setDelayBeforeCloseMillis`), and an unarmed gate drops its frames.
- **Re-entering `driverMutex_` or the `AudioEngine` mutex on the same thread** — call `tryStartDriver()` directly from `resume()` instead of `start()`; use lock-free `isStreamRunning()` from `isDriverRunning()`. `AudioContext::start()` does not acquire `driverMutex_`; it asserts the lock is already held when the driver is not initialized (via `scheduleAudioEvent` synchronous path). When already initialized, `start()` is a lock-free no-op so `source.start()` on the audio thread does not take the mutex.

---

_Maintenance: see [maintenance.md](maintenance.md)._
