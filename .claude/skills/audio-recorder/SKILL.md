---
name: audio-recorder
description: >
  AudioRecorder session model in react-native-audio-api (core/inputs/): session state and pause,
  start/reroute route waits, consumers, and where shared vs platform recorder code goes. Use when
  changing AudioRecorder, a platform recorder input or a recorder consumer, or debugging recorder
  start/stop/pause races. Trigger phrases: "AudioRecorder", "recorder session", "AudioConsumer",
  "reopenInput", "recorder pause", "recorder route change".
---

# AudioRecorder

Read `core/inputs/AudioRecorder.h`, `core/inputs/RecordingSessionManager.h` and
`core/inputs/RecorderConsumers.h` first; their doc comments describe the session model.

- Shared recorder behaviour goes in `AudioRecorder`, not in one platform input; platform files
  keep only the stream and routing. Never mirror consumer-owned state in the recorder.
- New session state is a `Phase` or a `SessionState` field, never a separate atomic; other
  per-session data goes in `SessionData`.
- `start()` / `reopenInput()` enter Starting / Rerouting before waiting for the route, and after
  the wait re-check that the session and `inputGeneration` are still theirs.
- `pause()` calls `input_->pause()` even when the system already stopped the input (iOS
  interruption).
- A new consumer is an `AudioConsumer` subclass (`core/AudioConsumer.h`), never a new slot in the
  recorder.
- When AudioEngine takes over stop-around-attach on iOS, `open()` only attaches and `start()`
  starts.
- Android: the Oboe stream holds its input's `shared_from_this`, so the input lives until
  `close()`: close on every stop, failed start and reroute.
