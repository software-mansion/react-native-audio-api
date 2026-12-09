---
name: utilities
description: >
  Overview of all shared utility helpers, data structures, and DSP primitives available in
  react-native-audio-api. Covers C++ utilities in common/cpp/audioapi/utils/,
  common/cpp/audioapi/core/utils/, common/cpp/audioapi/dsp/, and TypeScript utilities in
  src/utils/. Use this skill before writing new math, buffer management, or cross-thread code —
  check if a utility already exists. Trigger phrases: "add a new utility", "what helpers are
  available", "cross-thread communication", "audio buffer", "DSP math", "circular buffer",
  "lock-free queue", "off-thread", "SIMD buffer", "time conversion", "parameter automation",
  "audio constants", "TypeScript utils".
---

# Skill: Utilities

## `common/cpp/audioapi/utils/` — Core data structures & primitives

### `AudioArray.h` — float audio array (read header for full API)

Single-channel float buffer. The foundational data type. Use for any per-channel audio data.

Key operations: `zero()`, `sum(source, gain)`, `multiply(source)`, `copy(source)`, `copyReverse(...)`, `copyTo(float*)`, `copyWithin(...)`, `scale(float)`, `normalize()`, `getMaxAbsValue()`, `computeConvolution(kernel)`.

Access: `operator[]`, `begin()`/`end()`, `span()`, `subSpan(length, offset)`.

Constructors copy data — `AudioArray` always owns its buffer.

---

### `AudioBuffer.h` — multi-channel container (read header for full API)

Holds N channels of `AudioArrayBuffer`. Handles up/down-mixing automatically on `sum()` and `copy()`.

`sum()` and `copy()` between different channel counts apply the speaker mixing gains (4 → 2 halves, 4 → 1 quarters). When the extra channels are a node's own intermediate results and not a speaker layout (`ConvolverNode` true stereo), sum channel by channel with `getChannel(i)->sum(...)`.

Key operations: `getChannel(index)`, `getSharedChannel(index)`, `zero()`, `sum(source, interpretation)`, `copy(source)`, `copy(const float *const *channels, srcStart, dstStart, length)` (planar raw memory, one pointer per channel, no mixing); the `AudioBufferCopySource` concept, declared next to it, is true for every type `copy` accepts as a source, `deinterleaveFrom(float*, frames)`, `interleaveTo(float*, frames)`, `normalize()`, `scale(float)`.

Channel layout constants: `ChannelType` (namespace scope, shared by every alignment): `MONO=0`, `LEFT=0`, `RIGHT=1`, `CENTER=2`, `LFE=3`, `SURROUND_LEFT=4`, `SURROUND_RIGHT=5`.

Pass `const AudioBuffer &` between pipeline stages (encoders, remixers, recorder callback) instead of unpacking it into a `std::array<const float *, MAX_CHANNEL_COUNT>`: the data already lives in a pooled buffer by the time a worker sees it, and a pointer array only re-creates what `getChannel()` gives. Raw pointer arrays belong only at third-party boundaries (r8brain, AVFoundation, Opus, Oboe). `r8b::MultiChannelResampler::process(input, inputStart, length, output)` reads a slice of a buffer, so chunked resampling needs no pointer arithmetic either.

`getChannel()` returns a non-owning `AudioArray*`. `getSharedChannel()` returns `shared_ptr<AudioArrayBuffer>` (use for JSI transfer).

---

### `AudioArrayBuffer.hpp` — JSI-transferable audio array

`AudioArray` + `jsi::MutableBuffer`. Allows zero-copy transfer of audio data to JS as an `ArrayBuffer`. Use in `getChannelData()` patterns.

```cpp
// Typical usage in HostObject — no copy, JS sees the native memory
auto audioArrayBuffer = audioBuffer_->getSharedChannel(channel);
auto arrayBuffer = jsi::ArrayBuffer(runtime, audioArrayBuffer);
auto float32Array = runtime.global()
    .getPropertyAsFunction(runtime, "Float32Array")
    .callAsConstructor(runtime, arrayBuffer)
    .getObject(runtime);
float32Array.setExternalMemoryPressure(runtime, audioArrayBuffer->size());
```

---

### `CircularArray.hpp` — circular float buffer (read header)

`CircularArray<Base>` template; aliases `CircularAudioArray` and `CircularDSPAudioArray`. A circular queue for streaming audio. **Not thread-safe** — use only from one thread.

Key operations:

- `push_back(AudioArray&, size)` / `push_back(float*, size)` — write frames
- `pop_front(AudioArray&, size)` / `pop_front(float*, size)` — read oldest frames
- `pop_back(AudioArray&, size, offset)` — read newest frames
- `getNumberOfAvailableFrames()` — how many frames ready to read

Used in delay lines and streaming buffers. For a "newest window" ring (`AnalyserNode`,
worklets' `UIWorkletSnapshots`): size it to the window, `push_back(..., skipAvailableSpaceCheck
= true)` and `pop_back(..., size, 0, true)`; `push_back` throws for a block larger than the
ring, so pass only the block's newest `size` frames. Exported via `StableAPI.h`.

---

### `CircularOverflowableAudioArray.h` — overwritable circular buffer

Like `CircularAudioArray` but overwrites oldest data when full instead of rejecting. Use for recording input where you always want the latest data, not the oldest.

---

### `SpscChannel.hpp` — lock-free SPSC channel

Bounded single-producer, single-consumer queue built on aligned atomics. **Do not use directly — prefer `CrossThreadEventScheduler` or `TaskOffloader`** unless you need fine-grained control.

For full API see [api.md](api.md#spscchannelhpp--lock-free-spsc-channel).

---

### `CrossThreadEventScheduler.hpp` — JS→audio event queue

High-level wrapper over `SpscChannel` for scheduling lambdas from the JS thread to be executed on the audio thread. This is **the standard way** to send updates from JS to audio.

For full API see [api.md](api.md#crossthreadeventschedulerhpp--jsaudio-event-queue).

---

### `AlignedAllocator.hpp` — aligned STL allocator

STL-compatible allocator that guarantees `N`-byte alignment (default 16 bytes, SIMD-friendly). Use when creating buffers that will be processed by SIMD code in `VectorMath`.

For full API see [api.md](api.md#alignedallocatorhpp--aligned-stl-allocator).

---

### `MoveOnlyFunction.hpp` — non-copyable function wrapper

Backport of C++23 `std::move_only_function`. Use instead of `std::function` when the callable captures a move-only type (e.g. a `unique_ptr`).

For full API see [api.md](api.md#moveonlyfunctionhpp--non-copyable-function-wrapper).

---

### `Result.hpp` — Rust-style Result<T,E>

Represents either success (`Ok`) or error (`Err`). Use at API boundaries (e.g. `AudioRecorder::start()`). Use `NoneType` / `None` for void variants.

For full API see [api.md](api.md#resulthpp--rust-style-resultte).

---

### `BoundedPriorityQueue.hpp` — fixed-capacity sorted queue

Non-thread-safe `std::multiset` backed by an in-object block pool. Fixed compile-time capacity, node recycling, zero heap allocation — safe to use on the audio thread. `push` returns `false` when full instead of growing. Used by `ParamQueueBase` (AudioParam automation).

**Do not back this with `std::pmr`.** A `monotonic_buffer_resource` + `unsynchronized_pool_resource` needs a buffer whose size depends on the standard library's private bookkeeping, and libstdc++ needs far more of it than libc++ — a buffer sized against libc++ threw `std::bad_alloc` short of capacity on the Linux CI runner while passing locally on macOS. The block pool needs exactly `Capacity * SLOT_SIZE` bytes everywhere.

For full API see [api.md](api.md#boundedpriorityqueuehpp--fixed-capacity-sorted-queue).

---

### `TaskOffloader.hpp` — worker thread with SPSC input

Spawns a dedicated worker thread that processes items from a SPSC channel. Use when you need to offload a recurring task (e.g. file writing, decoding) to a dedicated thread.

For full API see [api.md](api.md#taskoffloaderhpp--worker-thread-with-spsc-input).

---

### `Benchmark.hpp` — timing utilities (dev/debug only)

Use `getExecutionTime()` for one-shot nanosecond timing. **Do not leave `logAvgExecutionTime` in production code.**

For full API see [api.md](api.md#benchmarkhpp--timing-utilities-devdebug-only).

---

### `AndroidLogTag.h` — logcat tags

Every logcat tag starts with `RNAudioAPI.`, so library lines can be filtered (`adb logcat | grep RNAudioAPI`). C++ writes `__android_log_print(level, RN_AUDIO_API_LOG_TAG("Component"), …)`; Kotlin writes `const val TAG = LogTag.PREFIX + "Component"` (`com.swmansion.audioapi.LogTag`). Never pass a bare string literal as a tag.

---

### `Path.h` — path strings and file:// URLs

```cpp
audioapi::path::lowercaseExtension(path)            // "wav" for "/tmp/Take.WAV", "" when none
audioapi::path::hasExtension(path, {"m4a", "mp4"})  // lowercase, no leading dot
audioapi::path::hasNonFileProtocol(path)            // http://, content://, ...
audioapi::path::fromFileUrl(fileUrlOrPath)          // file:// URL: strips and percent-decodes; plain path: unchanged
audioapi::path::toFileUrl(path)                     // inverse: file:// + percent-encoding
```

Pure string work, never touches the disk (that is `FileSystem.hpp`). JS passes local paths and `file://` URLs to native unchanged; `fromFileUrl` runs once, at the JSI boundary (`AudioDecoderHostObject`, `AudioFileUtilsHostObject`, `NodeOptionsParser`). Engine code below it only ever sees decoded filesystem paths, so never decode again there — percent-decoding is not idempotent and would turn a literal `%20` in a file name into a space. `toFileUrl` escapes every byte ≥ 0x80 itself instead of trusting `std::isalnum`, which follows the C locale and would let UTF-8 bytes through raw under e.g. Latin-1. The extension comes from the file name only, so a dot in a directory name is not mistaken for one. `decoding::pathHasExtension` is a different, older suffix match used by the decoder.

### `FileSystem.hpp` — path queries without `stat`

```cpp
audioapi::file_system::fileExists(path)     // false also when the path cannot be inspected
audioapi::file_system::fileSizeBytes(path)  // 0 when missing or unreadable
audioapi::file_system::removeFile(path)     // no-op when missing
```

Both wrap `std::filesystem` with an `error_code`, so they never throw. Use them instead of a local `::stat` helper; `fstat` on an fd you already opened is a different job and stays inline.

### `UnitConversion.h` — byte unit constants

```cpp
audioapi::KB_IN_BYTES   // 1024.0
audioapi::MB_IN_BYTES   // 1024 * 1024.0
audioapi::GB_IN_BYTES   // 1024^3.0
```

### `AudioLayout.h` — sample rate + channel count

`AudioLayout { float sampleRate; int channelCount; }` with a defaulted `operator==`. It is the file stream in `AudioFileProperties::stream` / `EncoderSettings::stream` and the `layout` of a `StreamFormat` (`encoding/StreamFormat.h`, which adds `maxFramesPerBuffer`). Hold a new pair of these as one `AudioLayout` and compare whole layouts (`inputLayout != outputLayout_`) rather than two fields. Storage typed for a native API stays native: the remux `TrackInfo` structs (`int32_t` from `AMediaFormat_getInt32`, `UInt32` from an ASBD) and the integer rates the Android encoder backends write into WAV headers and `MediaCodec` formats.

---

### `encoding/utils/ChannelRemixer.h` — encoder input → file channel count

Every encoder (iOS `IOSEncoder`, Android `AndroidEncoder`, common `OggOpusEncoder`) brings its input to the file's channel count through this, before any resampling: `ChannelRemixer(inputChannels, fileChannels, maxFrames, sampleRate)`, then `remix(channels, frames)` returns the file's channel pointers (the caller's own when the counts match). It applies `AudioBuffer::copy` speaker rules (quad and 5.1 mixed, LFE dropped, other counts discrete in order), so all file formats on both platforms get the same channels. Don't hand channel mapping to a platform converter (`AVAudioConverter.channelMap`, discrete layouts): it differs per platform and dropped the right channel on stereo → mono.

Above 2 channels the remixed channels are in WAVE order (L R C LFE, then the surrounds; Web Audio quad and 5.1 for 4 and 6), and every writer declares that order its own way: Android WAV a `WAVE_FORMAT_EXTENSIBLE` mask, `OggOpusEncoder` channel mapping family 1 and Android's `VorbisWebmBackend` (bundled libvorbisenc into `AMediaMuxer` WebM, identification and setup headers as `csd-0` / `csd-1`) after permuting into Vorbis order (`vorbis_order::kSourceChannel` in `encoding/utils/VorbisChannelOrder.h`), `IOSEncoder` an `AVAudioChannelLayout` on both the input format (`initWithCommonFormat:channels:` returns nil above 2) and the file settings. AAC and ALAC files on iOS only take their own centre-first layouts, so `IOSEncoder` asks the encoder for them (`kAudioFormatProperty_AvailableEncodeChannelLayoutTags`), gives the file the one holding the input's speakers and lets `AVAudioConverter` reorder by speaker label; ALAC ignores any other layout and declares its own, so a positional write mislabels every channel. The converter silently drops channels whose labels the target lacks, which is why ALAC refuses 4 and 8 channels: no layout it offers there (C L R Cs, front-centre 7.1) holds the input's speakers, so the lookup returns none. Per-format channel limits live in `AudioFileProperties::maxChannelCount`. Only the uncompressed formats (WAV, CAF, AIFF, µ-law, a-law) go past 7.1, up to `MAX_CHANNEL_COUNT`: channels 9+ name no speakers, so `waveLayoutTag` gives `kAudioChannelLayoutTag_DiscreteInOrder | n` (AVFoundation still needs a layout) and the Android WAV writer a zero mask. Opus stays at 8 although family 255 holds 255 channels: opusfile, and so `MiniAudioDecoder`, refuses family 255 (`OP_EIMPL`). Android pitfalls the suite found: `c2.android.aac.encoder` reads its input in the MPEG order of the AAC channel configuration (C L R …, LFE last), so `AndroidEncoder` permutes into it (`aacOrderSource`) and refuses 4, 7 and 8 channels, which no configuration holds with the input's speakers; a MediaCodec encoder may configure fewer channels than asked without failing (`c2.android.flac.encoder` takes 2), so `startCodec` compares the codec's output-format channel count; `AMediaMuxer` refuses WebM on a write-only descriptor. Android's Vorbis decoder (MediaCodec, which WebM falls to past miniaudio) outputs Vorbis order, so `AndroidDecoding` permutes `audio/vorbis` output back to WAVE order with the same table. libvorbisenc refuses a bit rate outside its tuned modes (at 48 kHz about 32–240 kb/s per uncoupled channel, so `FilePreset.High`'s 192 kb/s fails 7.1); `VorbisWebmBackend::nearestAcceptedBitRate` bisects towards a quality mode's bit rate instead of hardcoding libvorbis's tables. `MiniAudioDecoder` reorders instead of mixing by asking for the file's speakers sorted by `ma_channel` (WAVE order), and refuses ADTS, which dr_mp3 otherwise decodes as MP3 noise. Decoders must give the same WAVE order back: `IOSDecoding` ranks Core Audio labels by WAVE mask bit (`waveOrderRank` in `ios/audioapi/ios/core/utils/WaveChannelOrder.h`, next to `waveLayoutTag`, the layout `IOSEncoder` gives its input), because the label numbers put Ls/Rs before Rls/Rrs and Cs and so misorder 6.1 and 7.1. The Test Screen's "encoder" button (`encoderTest` in `packages/test-app-screen/src/EncoderTest.ts`) checks this per format, channel count and input rate on each platform; for lossless formats it also requires the exact length and an unbroken tone in every channel (a resampler mishandling block boundaries clicks there). It then checks that the path-taking APIs accept both `file://` URIs and plain paths. It tests general behaviour; it is not a list of regression cases for individual fixes.

Because the remix comes first, the rate converter after it always runs on the file's channel count. A channel-only input change therefore keeps the converter and rebuilds just the remixer. A rate change, or `close()`, must drain the converter first. r8brain holds back a group delay's worth of output: push silence until the output reaches `inputFrames × outRate / inRate` with `r8b::MultiChannelResampler::drain` (bounded by `getDrainSteps()` steps of `r8b::DRAIN_STEP_FRAMES`), which every streaming user calls rather than looping itself: `OggOpusEncoder`, `AndroidEncoder`, and the Android decoder at end of stream (without it, an MP3/AAC/FLAC decoded at another rate lost its last ~35 ms). `FfmpegDecoder` resamples with libswresample instead: it flushes swr once at end of stream (`convertAndAppend(nullptr, 0)`, skipped for HLS) and re-inits it on seek, or the last ~16 frames were lost and leaked into the next read after a seek. The iOS OS decoder needs nothing: `ExtAudioFile` with a client sample rate flushes its own converter. That bound comes from r8brain's own input latency (`getInLenBeforeOutPos(0)`), which grows with the downsampling ratio (about 1700 frames at 44.1 → 48 kHz, 57000 at 192 → 8 kHz); a fixed 64-step bound dropped up to 200 ms of tail. `AVAudioConverter` needs `primeMethod = Normal` (`None` starts every converter with about 3 ms of zeros) and an `EndOfStream` input pass (`IOSEncoder::drainConverter`). Without a drain, `encodeAudioData` with many short buffers lost nearly all of its audio.

Call `convertToBuffer` until it stops returning `HaveData` (`convertAndWrite` in `IOSEncoder`), never once per chunk. When resampling, one chunk's output can overflow the output buffer (4096 frames at 44.1 → 48 kHz is 4458.2 frames for a 4458-frame buffer); the converter then keeps the rest of the no-copy input buffer and reads it on the next call, after `encode()` has refilled that memory with the next chunk. That clicked at every chunk boundary of M4A/WAV/FLAC files.

## `common/cpp/audioapi/core/utils/` — Node and context utilities

### `Constants.h` — global audio constants

```cpp
RENDER_QUANTUM_SIZE   = 128      // frames per render block — never hardcode 128
MAX_FFT_SIZE          = 32768
MAX_CHANNEL_COUNT     = 32
OCTAVE_RANGE          = 1200     // cents per octave
PI                    = std::numbers::pi_v<float>
MOST_POSITIVE_SINGLE_FLOAT / MOST_NEGATIVE_SINGLE_FLOAT
PROMISE_VENDOR_THREAD_POOL_WORKER_COUNT = 4
```

---

### `AudioDestructor.hpp` — off-thread destruction

Offloads `shared_ptr` destruction to a dedicated worker thread. Use for any object whose destructor may block or deallocate large buffers — both are forbidden on the audio thread.

For full API see [api.md](api.md#audiodestructorhpp--off-thread-destruction).

---

### `ParamChangeEvent.hpp` — AudioParam automation event

Represents a single Web Audio API automation command (`setValueAtTime`, `linearRampToValueAtTime`, etc.). Move-only. Used exclusively within `AudioParamEventQueue` — do not construct outside of `AudioParam` scheduling methods.

For full API see [api.md](api.md#paramchangeeventhpp--audioparam-automation-event).

---

### `AudioParamEventQueue.h` — sorted automation event queue

Stores and processes `ParamChangeEvent` objects in time order on the audio thread. Read the header for full API.

---

### `AudioGraphManager.h` — thread-safe graph mutation queue

Queues connect/disconnect operations from the JS thread for application before each render pass. Do not call its methods directly — go through `AudioNode::connect()`/`disconnect()`. Read the header for implementation details.

---

### `Locker.h` — nullable mutex RAII wrapper

RAII mutex wrapper that can hold `nullptr` (no-op). Supports `Locker::tryLock(mutex)` for non-blocking acquisition. **Do not use on the audio thread.** Locks are forbidden in `processNode()`.

---

### Other `core/utils/` classes

- **`AudioThreadGate.h`** — lock-free "armed flag + in-flight count": an audio callback takes `enter()` first; a control thread `disarmAndWait()`s for every pass taken before it. Use it for any "stop the callback, then free what it reads" hand-off; never hand-roll one with acquire/release (store-buffering race, see `thread-safety-itc`).
- Decoding lives in `common/cpp/audioapi/decoding/`, not here. `AudioDecoding.h` decodes a whole source to an `AudioBuffer` (`decodeWithFilePath`, `decodeWithMemoryBlock`) and exposes the loop both paths share, `audiodecoding::decodeFrames(decoder, maxFrames)`: it reads up to `maxFrames` from the decoder's current position and returns `nullptr` once nothing is left. `AudioDecodeStream.h` keeps a decoder open to pull bounded chunks (`read`, `seek`, `close`); it is not thread-safe, its owner serializes the calls. Reuse `decodeFrames` instead of writing another `readPcmFrames` loop: successive calls are sample-exact with one whole decode, which `AudioDecodeStreamTest` checks for several chunk sizes, with and without resampling.
- **`AudioFileWriter.h`** — writes PCM to audio files. Read the header.
- **`AudioRecorderCallback.h`** — the JS `onAudioReady` `AudioConsumer` (resamples/remixes on the recorder's effects worker). Internal.
- **`worklets/WorkletsRunner.h`** — manages JS worklet execution on the audio thread. Internal.

---

## `android/src/main/cpp/audioapi/android/utils/` — JNI helpers

### `JniUtils.h` — calling Kotlin from native code (`audioapi::android::jni_utils`)

- `callJava<T>(call)` runs `call` attached to the JVM with the app's class loader (any thread) and returns `SystemResult<T>`; a Kotlin exception becomes the error with its own message (`messageOf`, not `what()`), any other throw its `what()`.
- `optionalJString` (null for nullopt), `jsNameJString` / `optionalJsNameJString` (a `NamedInJs` enum's JS name, which the mirroring Kotlin enum parses).

Used by `AndroidAudioSystem`; reach for it before hand-writing `ThreadScope` + try/catch around a Kotlin call.

### `utils/ThreadUtils.kt` (Kotlin, `com.swmansion.audioapi.utils`) — waiting for another thread's answer

- `awaitAnswer(timeoutMs) { future -> … }` blocks the calling (native) thread until a callback completes the `CompletableFuture`, rethrowing the callback's own exception (not `ExecutionException`), and fails after `timeoutMs` (pass one when the target queue can drop posts silently, as RN's native-modules queue does at teardown).
- `CompletableFuture<Unit>.completeWithError(error: String?)` completes a component's `(String?) -> Unit` callback answer.

The Android counterpart of iOS `runOnMainThread` (`ios/audioapi/ios/utils/IOSUtils.h`); used by the Kotlin `AudioSystem` for main-thread and notification-thread calls.

## `common/cpp/audioapi/dsp/` — DSP helpers

### `AudioUtils.h` — inline DSP math

Provides `timeToSampleFrame()`, `sampleFrameToTime()`, `getNyquistFrequency()`, `linearInterpolate()`, `linearToDecibels()`, `decibelsToLinear()`, `uint8ToFloat()` (LE int16 bytes → float).

For full API see [api.md](api.md#audioutilshpp--inline-dsp-math).

---

### `AudioBufferPool.hpp` — preallocated planar buffers by pointer

`AudioBufferPool<N>` owns N `AudioBuffer`s and hands them out as `AudioBufferLease`s, a `unique_ptr` whose deleter returns the buffer to the pool through a lock-free `SlotFreeList` (any thread, never blocks, no allocation). For the usual case (the audio thread copies each buffer for a worker) use `AudioBufferOffloader` below rather than wiring a pool to a `TaskOffloader` yourself. The lease travels through the `TaskOffloader` message by move, dropping it anywhere returns the buffer. Not `shared_ptr`: its control block would allocate on the audio thread.

---

### `AudioBufferOffloader.hpp` — audio-thread buffers to a worker

A 32-slot `AudioBufferPool` plus a `TaskOffloader<PendingFrames>` behind one deliver callback. `start(StreamFormat)` sizes the pool and starts the worker (false on an unusable format or out of memory), `push(source, numFrames)` copies into a slot through `AudioBuffer::copy` and sends it; `source` is constrained by `AudioBufferCopySource` (from `AudioBuffer.hpp`) to what `copy` takes: raw channel pointers (the audio thread) or an `AudioBuffer`, mixed to the started channel count (never blocks or allocates; drops when no slot is free), `stop()` drains every queued buffer to the callback, joins, frees the pool. The owner stops feeding `push()` before `start` / `stop`. The callback gets the lease (`PendingFrames`) and can drop it early to free the slot before slow work. Used by `AudioFileWriter` (encoder) and `RecorderConsumers` (effects worker). Declare it last in the owner, so its worker joins before what the callback touches is destroyed.

---

### `VectorMath.h` — SIMD-optimized vector math

SIMD-accelerated array operations (Apple Accelerate/vDSP when `HAVE_ACCELERATE` is set by the podspec, otherwise ARM NEON / x86 SSE2). Use for per-channel hot-path processing. Read the header for available functions before writing manual loops. `interleave`/`deinterleave` handle any channel count (planar pointers <-> channel-interleaved); on Accelerate stereo goes through `vDSP_ctoz`/`vDSP_ztoc` and N channels through one strided `vDSP_vsadd` per channel, so platform code should call these rather than hand-roll a repack. The recorder pipeline is planar end to end (`AudioRecorder::onInputFrames`, `AudioFileWriter`, `AudioEncoder::encode` take one pointer per channel; `AudioConsumer::write` gets the planar pool `AudioBuffer`); the only repacks are Oboe's interleaved input on Android and the encoder backends' fused interleave-while-quantize.

---

### `FFT.h` / `Convolver.h` / `Resampler.h` / `WaveShaper.h` / `Windows.hpp`

Higher-level DSP blocks. Read each header before use.

---

### `SpectrumAnalyser.h` — shared windowed-FFT magnitude spectrum

Owns FFT scratch state (Blackman window, temp array, complex scratch, magnitude
output) for the windowed-FFT → linear-magnitude → exponential-smoothing pipeline.
Shared by `AnalyserNode` (`core/analysis/`) and `WorkletNode`
(`react-native-audio-worklets`, frequency-domain mode) to avoid duplicating that
math — each node keeps its own input buffering/threading and just calls
`analyze(timeDomain, smoothingTimeConstant)`, then reads `getMagnitudeData()`.
Exported via `StableAPI.h` for the worklets extension package. Not thread-safe;
call `analyze()`/`setFFTSize()` from a single thread.

---

## `src/utils/` — TypeScript utilities

### `index.ts`

```ts
import { clamp, toFloat32Array, assertFiniteSequence } from './utils';

clamp(value, min, max); // clamp a number to [min, max]
toFloat32Array(values); // number[] → Float32Array (passthrough if already)
toFloat32Array(undefined); // → undefined (overload)
assertFiniteSequence(values, errorMessage); // throws TypeError if any value is non-finite
```

Use `toFloat32Array` when accepting `number[] | Float32Array` options. Use `assertFiniteSequence` in options validators (e.g. PeriodicWave `real`/`imag`).

### `paths.ts`

```ts
import {
  isRemoteSource,
  isBase64Source,
  isDataBlobString,
} from './utils/paths';

isRemoteSource(url); // true if starts with http:// or https://
isBase64Source(data); // true if 'data:audio/...;base64,...'
isDataBlobString(data); // true if starts with 'blob:'
```

Use before passing a URL/path to decoder or streaming APIs to determine the source type.

### `androidReleaseAsset.ts`

`isAndroidReleaseAssetName(source)` is true only in an Android release build for a string with no `file://` and no leading `/`: the `res/raw` name `Image.resolveAssetSource` gives a bundled `require`d file. Those go through `NativeAudioAPIModule.readAndroidReleaseAssetBytesAsBase64`; every other string reaches native as a file. Checking only for `file://` sent absolute paths to the asset reader, which never found them, so users had to add `file://` themselves. Kept out of `paths.ts` so that module stays free of `react-native`. Used by `AudioDecoder` and `useAudioSourceLoader`.

---

### `filePresets.ts`

```ts
import FilePreset from './utils/filePresets';

FilePreset.Low; // 22050 Hz, 48kbps,  16-bit
FilePreset.Medium; // 44100 Hz, 128kbps, 16-bit
FilePreset.High; // 48000 Hz, 192kbps, 24-bit
FilePreset.Lossless; // 48000 Hz, 320kbps, 24-bit, FLAC L8
```

Use when configuring `AudioRecorder` file output instead of building `FilePresetType` objects manually.

---

_Maintenance: see [maintenance.md](maintenance.md)._
