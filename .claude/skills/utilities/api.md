# Utilities API Reference — Full .hpp Documentation

> This file contains the detailed API documentation for template/inline utilities in `common/cpp/audioapi/utils/`, `common/cpp/audioapi/core/utils/`, and `common/cpp/audioapi/dsp/`.
>
> For a concise overview and when-to-use guidance, see [SKILL.md](SKILL.md).

---

## `SpscChannel.hpp` — lock-free SPSC channel

Bounded single-producer, single-consumer queue built on aligned atomics. **Do not use directly — prefer `CrossThreadEventScheduler` or `TaskOffloader`** unless you need fine-grained control.

```cpp
// Create a channel
auto [sender, receiver] = channels::spsc::channel<MyType>(capacity);
// Optional template params: OverflowStrategy, WaitStrategy

// Sender (producer thread)
sender.try_send(value);   // non-blocking, returns ResponseStatus
sender.send(value);       // blocks until space available

// Receiver (consumer thread)
ResponseStatus s = receiver.try_receive(value);  // non-blocking
T val = receiver.receive();                       // blocks until data available
```

**OverflowStrategy:**

- `WAIT_ON_FULL` (default) — `try_send` returns `CHANNEL_FULL` when full
- `OVERWRITE_ON_FULL` — overwrites oldest element (use with `BUSY_LOOP`)

**WaitStrategy** (affects blocking `send`/`receive`):

- `BUSY_LOOP` (default) — spin loop; lowest latency, highest CPU
- `YIELD` — `std::this_thread::yield()`; lower CPU, higher latency
- `ATOMIC_WAIT` — `std::atomic::wait()`; good for long waits (destructor threads)

**ResponseStatus:** `SUCCESS`, `CHANNEL_FULL`, `CHANNEL_EMPTY`, `SKIP_DUE_TO_OVERWRITE`.

Real capacity rounds up to next power of two.

---

## `CrossThreadEventScheduler.hpp` — JS→audio event queue

High-level wrapper over `SpscChannel` for scheduling lambdas from the JS thread to be executed on the audio thread. This is **the standard way** to send updates from JS to audio.

```cpp
// Declaration (e.g. in AudioNode or AudioParam)
CrossThreadEventScheduler<MyNode> eventScheduler_{/*capacity=*/64};

// JS thread — schedule a change
eventScheduler_.scheduleEvent([newValue](MyNode &node) {
    node.setSomething(newValue);
});
// returns false if queue is full (drop the event or handle it)

// Audio thread — drain all pending events before processNode()
eventScheduler_.processAllEvents(*this);
```

Template parameter `T` is the type passed by reference to each event lambda. For `AudioNode` subclasses, `T = BaseAudioContext` (events are called with the context). For `AudioParam`, `T = AudioParam` itself.

Not copyable. Use `std::shared_ptr` if shared ownership is needed across threads.

---

## `AlignedAllocator.hpp` — aligned STL allocator

STL-compatible allocator that guarantees `N`-byte alignment. Default alignment is 16 bytes (SIMD-friendly).

```cpp
// 16-byte aligned float vector (default)
std::vector<float, AlignedAllocator<float>> buf(1024);

// Custom alignment (e.g. 64 bytes for AVX-512)
std::vector<float, AlignedAllocator<float, 64>> buf(1024);
```

Use when creating buffers that will be processed by SIMD code in `VectorMath`.

On Apple platforms, blocks of 4 MiB or more bypass malloc and are mapped with `mmap` / `munmap`. Apple's malloc keeps freed large blocks in the process footprint (measured on an iPhone 15 Pro: 453 MB still charged after a 440 MB decoded buffer was freed, and 1382 MB while a buffer grown by x1.5 held 440 MB), `munmap` returns them at once. Android returns them on `free` already, so it keeps the plain path. Consequences: `deallocate` must receive the same element count as `allocate` (true for `std::vector`), and `Align` cannot exceed 4096. Mappings carry the `VM_MEMORY_APPLICATION_SPECIFIC_1` tag so vmmap / memgraph report decoded audio apart from `VM_ALLOCATE`. Under AddressSanitizer (`RN_AUDIO_API_DIRECT_MAPPING` is 0) every block stays on malloc, because ASan cannot see overflows of a kernel mapping — `AlignedAllocatorDeathTest` in `tests_asan` guards that.

Whole-file byte blocks in the decode path use the same allocator through `decoding::EncodedBytes` (`decoding/DecoderSource.h`): `EncodedMemorySource::data`, `RawPcmSource::data`, `AudioFileSourceOptions::data`, and each backend's owned copy. Use that alias, not `std::vector<uint8_t>`, for any new buffer that holds an encoded file — the two vector types do not convert into each other.

---

## `MoveOnlyFunction.hpp` — non-copyable function wrapper

Backport of C++23 `std::move_only_function`. Use instead of `std::function` when the callable captures a move-only type (e.g. a `unique_ptr`).

```cpp
audioapi::move_only_function<void(BaseAudioContext&)> event = [ptr = std::move(uniquePtr)](BaseAudioContext &) {
    ptr->doSomething();
};
// move into the scheduler
eventScheduler_.scheduleEvent(std::move(event));
```

Not copyable. Throws `std::bad_function_call` if invoked when empty.

---

## `Result.hpp` — Rust-style Result<T,E>

Represents either success (`Ok`) or error (`Err`). Used at API boundaries (e.g. `AudioRecorder::start()`).

```cpp
// Creating
Result<std::string, std::string> res = Ok(std::string("path/to/file"));
Result<std::string, std::string> err = Err(std::string("permission denied"));

// Checking and extracting
if (result.is_ok()) {
    std::string path = std::move(result).unwrap();
}
if (result.is_err()) {
    std::string msg = std::move(result).unwrap_err();
}

// With default
std::string path = std::move(result).unwrap_or(std::string("default"));

// Transforming
auto mapped     = std::move(result).map([](std::string s) { return s.size(); });
auto mapped_err = std::move(result).map_err([](std::string e) { return -1; });

// Chaining
auto chained = std::move(result).and_then([](std::string s) -> Result<int, std::string> {
    return Ok(42);
});
```

Use `NoneType` / `None` for void variants: `Result<NoneType, std::string>`.

---

## `BoundedPriorityQueue.hpp` — fixed-capacity sorted queue

Non-thread-safe sorted container with a **compile-time** capacity. Wraps `std::multiset` over an in-object `FixedBlockPool`, so no operation touches the heap.

```cpp
BoundedPriorityQueue<MyEvent, 64, ByTime> queue;  // capacity, comparator

queue.push(event);       // insert in sorted order, false if full (never grows)

MyEvent e;
queue.pop(e);            // remove smallest into e, false if empty
queue.pop();             // discard smallest

const MyEvent &front = queue.peekFront();  // smallest
const MyEvent &back = queue.peekBack();    // largest

queue.isEmpty(); queue.isFull();
queue.size();

// Heterogeneous lookups need a transparent comparator (`using is_transparent = void;`)
auto it = queue.lowerBound(time);   // first element with key >= time
auto it = queue.upperBound(time);   // first element with key > time
queue.erase(it, queue.end());       // range erase

auto node = queue.extract(it);      // detach without deallocating
node.value().time = newTime;        // mutate the key while detached
queue.insert(queue.upperBound(newTime), std::move(node));  // reinsert, no allocation
```

Template arguments are constrained: positive capacity, move-constructible `T`, and a comparator that is a strict weak ordering over `T`; `push` requires the argument to construct a `T`, and `lowerBound`/`upperBound` require the comparator to accept the key type. Misuse is a constraint failure naming the violated requirement, not a wall of container errors.

Storage is `Capacity * roundUp(sizeof(T) + 4 * sizeof(void *), alignof(node))` bytes, in-object and reserved up front. `PoolAllocator::allocate` `static_assert`s the real node type against the slot size, so an insufficient estimate is a compile error, never a runtime `bad_alloc`.

Used by `ParamQueueBase` (parameter automation event storage on the audio thread) and `DeferredEventQueue` (pending `onended` dispatches).

---

## `TaskOffloader.hpp` — worker thread with SPSC input

Spawns a dedicated worker thread that processes items from a SPSC channel. Use when you need to offload a recurring task (e.g. file writing, decoding) to a dedicated thread.

```cpp
TaskOffloader<AudioData,
    OverflowStrategy::WAIT_ON_FULL,
    WaitStrategy::ATOMIC_WAIT> offloader{
    /*capacity=*/64,
    [](AudioData data) {    // runs on worker thread
        writeToFile(data);
    }
};

// Push work from one thread at a time (single producer)
offloader.send(std::move(audioData));
```

Not copyable or movable. The destructor (or `shutdown()`) runs every task already queued, then joins the thread. Internally the channel carries `std::optional<T>` and an empty one is the stop request, so `T` has no requirements beyond being movable.

---

## `Benchmark.hpp` — timing utilities (dev/debug only)

```cpp
#include <audioapi/utils/Benchmark.hpp>

// One-shot timing — returns nanoseconds
double ns = audioapi::benchmarks::getExecutionTime([]{ doSomething(); });

// Running average with logging (NOT thread-safe, not for production)
audioapi::benchmarks::logAvgExecutionTime("render quantum", []{ renderAudio(); });
```

**Do not leave `logAvgExecutionTime` in production code.**

---

## `AudioDestructor.hpp` — off-thread destruction

Offloads `shared_ptr` destruction to a dedicated worker thread. Use for any object whose destructor may block or deallocate large buffers — both are forbidden on the audio thread.

```cpp
// Typically owned by AudioContext or BaseAudioContext
AudioDestructor<AudioNode> destructor;

// Audio thread — hand off a node for destruction without blocking
bool ok = destructor.tryAddForDeconstruction(std::move(nodePtr));
// if false (queue capacity=1024 is full), the shared_ptr is NOT moved
```

The worker thread blocks on receive and drops the `shared_ptr`, triggering the destructor off the audio thread.

---

## `ParamChangeEvent.hpp` — AudioParam automation event

Represents a single Web Audio API automation command (`setValueAtTime`, `linearRampToValueAtTime`, etc.). Stores timing, start/end values, and a `calculateValue_` lambda. Move-only.

```cpp
ParamChangeEvent event(
    startTime, endTime, startValue, endValue,
    [](double start, double end, float startVal, float endVal, double currentTime) -> float {
        return computedValue;  // interpolation logic
    },
    ParamChangeEventType::LINEAR_RAMP
);

event.getStartTime(); event.getEndTime();
event.getStartValue(); event.getEndValue();
event.getCalculateValue();   // the interpolation lambda
event.getType();

// Mutators used by AudioParamEventQueue when adjusting event boundaries:
event.setEndTime(t); event.setStartValue(v); event.setEndValue(v);
```

Used exclusively within `AudioParamEventQueue`. Do not construct outside of `AudioParam` scheduling methods.

---

## `AudioUtils.h` — inline DSP math

```cpp
#include <audioapi/dsp/AudioUtils.h>
using namespace audioapi::dsp;

size_t frame = timeToSampleFrame(time, sampleRate);   // double → size_t
double t     = sampleFrameToTime(frame, sampleRate);  // int → double
float nyquist = getNyquistFrequency(sampleRate);      // sampleRate / 2

// Linear interpolation with edge-case handling (extrapolates at end of array)
float v = linearInterpolate(span, firstIndex, secondIndex, factor);

float db     = linearToDecibels(linearValue);    // 20 * log10(v)
float linear = decibelsToLinear(dbValue);        // 10^(db/20)
```
