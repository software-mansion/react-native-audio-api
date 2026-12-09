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

- Pass `const AudioBuffer &` between stages; raw channel-pointer arrays only at third-party
  boundaries.
- `AudioBuffer` `sum` / `copy` across channel counts apply speaker-layout gains. For non-speaker
  intermediate channels (a true-stereo convolver) sum per channel instead.
- Hold sample rate and channel count together as one `AudioLayout` (`utils/AudioLayout.h`).
- Newest-window ring buffer (`CircularArray`): size it to the window, `push_back(..., size, true)`
  and `pop_back(..., size, 0, true)`; without the skip flags a full ring throws on the next write
  and a partly refilled one on the read. Push only the newest `size` frames: a larger `push_back`
  throws regardless.
- Don't back `BoundedPriorityQueue` with `std::pmr`: libstdc++ needs more bookkeeping space than
  libc++, so it runs out short of capacity on Linux CI only.
- Encoded-file bytes use `decoding::EncodedBytes`, not `std::vector<uint8_t>`.
- Remix channels with `ChannelRemixer`, not `AVAudioConverter.channelMap`.
