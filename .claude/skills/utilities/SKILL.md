---
name: utilities
description: >
  Shared C++ and TypeScript helpers in react-native-audio-api: buffers, ring buffers, queues,
  allocators, DSP primitives, channel remixing, time conversion. Use before writing new math,
  buffer management or cross-thread code, to reuse what exists and avoid its known traps.
  Trigger phrases: "add a new utility", "what helpers are available", "audio buffer", "DSP math",
  "circular buffer", "lock-free queue", "SIMD buffer", "time conversion", "audio constants",
  "TypeScript utils", "ChannelRemixer", "AlignedAllocator".
---

# Utilities

Before writing a helper, list `common/cpp/audioapi/utils/`, `common/cpp/audioapi/core/utils/`,
`common/cpp/audioapi/dsp/` and `src/utils/`; the headers are documented. Cross-thread primitives
are covered in `thread-safety-itc`.

- Pass `const AudioBuffer &` between stages; raw channel-pointer arrays only at third-party
  boundaries (r8brain processes slices).
- `AudioBuffer` sum/copy apply speaker-layout gains. For non-speaker intermediate channels (a
  true-stereo convolver) sum per channel instead.
- Hold sample rate and channel count together as one `AudioLayout` (`utils/AudioLayout.h`).
- Newest-window ring buffer: size it to the window and push only the newest `size` frames; a
  larger `push_back` throws.
- Don't back `BoundedPriorityQueue` with `std::pmr`: libstdc++ and libc++ book-keep differently
  and it threw `bad_alloc` only on CI.
- `AlignedAllocator` on Apple mmaps blocks of 4 MiB and more: `deallocate` must get the same
  count, and `Align` must be at most 4096.
- Encoded-file bytes use `decoding::EncodedBytes`, not `std::vector<uint8_t>`.
- Remix channels with `ChannelRemixer`, not `AVAudioConverter.channelMap`.
