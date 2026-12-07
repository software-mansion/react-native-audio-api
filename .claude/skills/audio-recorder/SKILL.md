---
name: audio-recorder
description: >
  AudioRecorder session model in react-native-audio-api (core/inputs/): session phases and pause,
  start/reopen routing races, consumers, the RecordingSessionManager lock, and where shared vs
  platform recorder code goes. Use when changing AudioRecorder, a platform input, a recorder
  consumer or RecordingSessionManager, or debugging recorder start/stop/pause races. Trigger
  phrases: "AudioRecorder", "recorder session", "AudioConsumer", "RecordingSessionManager",
  "reopenInput", "recorder pause", "recorder route change".
---

# AudioRecorder

Read `core/inputs/AudioRecorder.h`, `core/inputs/RecordingSessionManager.h` and
`core/inputs/RecorderConsumers.h` first; their doc comments describe the session model.

- Shared recorder behaviour goes in `AudioRecorder`, not in one platform input; platform files
  keep only the stream and routing. Never mirror consumer-owned state in the recorder.
- Phase and pause are separate dimensions, changed only by `setSessionState`. Add a phase, never
  a separate atomic.
- Per-session data goes in `SessionData`; phase- or pause-dependent data in `SessionState`.
- `start()` / `reopenInput()` claim the session, then route; after the route wait they re-check the
  session id and generation. A reroute during Starting is allowed; a failed start stops with its
  own generation.
- `pause()` calls `input_->pause()` even when the system already stopped the input (iOS
  interruption).
- A new consumer is an `AudioConsumer` subclass (`core/AudioConsumer.h`), never a new slot in the
  recorder.
- When AudioEngine takes over stop-around-attach on iOS, `open()` only attaches and `start()`
  starts.
- The manager's mutex is a leaf: forwards copy the occupant under it and call the recorder
  unlocked, and no `shared_ptr` to a recorder is dropped under it (a destructor would run there).
- `~AudioConsumerHostObject` is out of line on purpose: it is the key function that keeps
  cross-library `getHostObject` casts working.
