---
name: audio-utilities
description: >
  Shared C++ and TypeScript helpers in react-native-audio-api: where they live, and the traps in
  AudioBuffer mixing, ring buffers, BoundedPriorityQueue, encoded-file bytes and channel remixing.
  Use before writing new math, DSP or buffer-management code, to reuse what exists and avoid its
  known traps. Trigger phrases: "add a new utility", "what helpers are available", "DSP math",
  "circular buffer", "time conversion", "audio constants", "TypeScript utils", "ChannelRemixer".
---

# Utilities

Before writing a helper, list `common/cpp/audioapi/utils/`, `common/cpp/audioapi/core/utils/`,
`common/cpp/audioapi/dsp/` and `src/utils/`. Cross-thread primitives are covered in
`thread-safety-itc`.

- `AudioBuffer` `sum` / `copy` across channel counts apply speaker-layout gains. For non-speaker
  intermediate channels (a true-stereo convolver) sum per channel instead.
- Don't back `BoundedPriorityQueue` with `std::pmr`: libstdc++ needs more bookkeeping space than
  libc++, so it runs out short of capacity on Linux CI only.
- Remix channels with `ChannelRemixer`, not `AVAudioConverter.channelMap`.
- Drain a streaming resampler on a rate change or close (`r8b::MultiChannelResampler::drain`),
  or its last group delay of audio is lost.
