# AudioRecorder (not an AudioNode)

> Supporting file for the `audio-nodes` skill.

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
manager keeps what it recorded, as for every stop. The session's data lives in one `SessionData` (the
atomic `SessionState`, session id, input generation, stream format; guarded by `controlMutex_`); put new
per-session data there, and anything that changes with the phase or the pause into `SessionState`. Everything that
happens to recorded frames lives in `RecorderConsumers` (`core/inputs/RecorderConsumers.h`, the
recorder's `consumers_`): one list of `AudioConsumer`s (`core/AudioConsumer.h`:
`prepare` / `consume(const AudioBuffer &, numFrames) -> Result` / `reprepare` / `close -> Result`).
A consumer whose stream ends in a value derives from `ProducingAudioConsumer<Output>`: it
implements `finish()` and `reprepare()`, and whoever holds its typed pointer calls `takeOutput()`
after the stop, so `RecorderConsumers` never sees output types. The session's `AudioFileWriter`
is the one entry created here (`file_`): `detach` / `disableFile` unlist it unclosed and `finalize`
closes it with no mutex held. Added consumers are still closed inside `detach`, before the session
is released, so one listed on two recorders is never closed after the next session prepared it. A listed
consumer's failed `close()` is reported as the recorder's error event, like a failed `consume()`. All of
them are fed by one effects worker (an `AudioBufferOffloader` sized per format; `worker_.stop()`
is the drain); the writer queues into its own `AudioBufferOffloader`, so encoding and rotation
never stall the other consumers. `prepare` at start, `reprepare` on a format change (drain, then
each prepared consumer's own `reprepare`: by default `close` + `prepare`; the writer overrides it to keep
its file), `detach` at the end (drain, close every listed consumer, move the writer out unclosed),
`finalize` closes the file with no mutex held. Disabling the file mid-session drops the buffers
still queued for the effects worker. `push()` also drops a buffer, before any consumer sees it, when no pool slot is free (the worker fell `POOL_SIZE` buffers behind).
A new consumer is an `AudioConsumer` subclass, never a new slot: `AudioRecorderCallback` (JS
`onAudioReady`, created by the installer's `createAudioReadyConsumer` and added by JS `onAudioReady`) and the adapter's `RecorderAdapterConsumer`
(added by JS `AudioRecorder.connect` through `addConsumer`, from the node HostObject's `consumer`
getter) are listed with `AudioRecorder::addConsumer` / `removeConsumer`; the recorder knows no
concrete consumer but the file. The adapter is split in two: `RecorderAdapterConsumer` owns the
ring buffers and the resampler (`prepare` sizes them, `consume` writes, `close` waits for a render
quantum in flight and frees them, `render` reads on the audio thread), and `RecorderAdapterNode` is
a plain `AudioNode` whose `processNode` calls `consumer_->render()`. They share only the consumer,
so the recorder never extends a graph node's lifetime; once the node is gone, its consumer's frames
reach no one. `RecorderConsumers` never calls a consumer concurrently nor on the audio thread, so a consumer needs no locks of its own for those
calls: the worker's `deliver()` holds `consumersMutex_` while it feeds the list, the recorder's control calls are serialized by `controlMutex_`, and `remove()` unlists the consumer under `consumersMutex_` before it calls `close()` without it, so the worker can no longer reach it. A consumer that another thread also reads synchronizes that side itself:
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
(`RecorderAdapterConsumer::prepare`) and the session's file paths (the writer's output, taken
after `close()`) are not mirrored in the recorder.
