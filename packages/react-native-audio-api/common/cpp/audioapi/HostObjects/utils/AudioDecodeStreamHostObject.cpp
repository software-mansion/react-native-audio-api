#include <audioapi/HostObjects/sources/AudioBufferHostObject.h>
#include <audioapi/HostObjects/utils/AudioDecodeStreamHostObject.h>
#include <audioapi/jsi/JsiPromise.h>

#include <jsi/jsi.h>
#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

AudioDecodeStreamHostObject::AudioDecodeStreamHostObject(
    jsi::Runtime *runtime,
    const std::shared_ptr<react::CallInvoker> &callInvoker,
    std::shared_ptr<audiodecoding::AudioDecodeStream> stream)
    : stream_(std::move(stream)),
      // Detached: the last owner of the lane can be the garbage collector (this object, or a
      // promise executor function JS has not collected yet), which must not wait for the tasks
      // still queued. The worker runs them, then stops on its own.
      lane_(
          std::make_shared<SerialTaskExecutor>(
              SerialTaskExecutor::DEFAULT_CAPACITY,
              task_offloader::ShutdownPolicy::Detach)),
      promiseVendor_(std::make_shared<PromiseVendor>(runtime, callInvoker, lane_)) {
  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(AudioDecodeStreamHostObject, sampleRate),
      JSI_EXPORT_PROPERTY_GETTER(AudioDecodeStreamHostObject, numberOfChannels),
      JSI_EXPORT_PROPERTY_GETTER(AudioDecodeStreamHostObject, duration));
  addFunctions(
      JSI_EXPORT_FUNCTION(AudioDecodeStreamHostObject, read),
      JSI_EXPORT_FUNCTION(AudioDecodeStreamHostObject, seek),
      JSI_EXPORT_FUNCTION(AudioDecodeStreamHostObject, close));
}

AudioDecodeStreamHostObject::~AudioDecodeStreamHostObject() {
  // Dropping the last reference to the stream closes its decoder, which can take a codec
  // teardown: not inside the garbage collector. The lane drops it, after the reads still
  // queued, which hold references of their own.
  if (lane_ == nullptr) {
    // Closed: `close` already released the decoder on the lane.
    return;
  }
  lane_->schedule([stream = std::move(stream_)]() mutable { stream.reset(); });
}

jsi::Object AudioDecodeStreamHostObject::createJsObject(
    jsi::Runtime &runtime,
    const std::shared_ptr<AudioDecodeStreamHostObject> &hostObject) {
  auto object = jsi::Object::createFromHostObject(runtime, hostObject);
  object.setExternalMemoryPressure(
      runtime, OPEN_DECODER_MEMORY_PRESSURE + hostObject->stream_->encodedSizeInBytes());
  return object;
}

namespace {

PromiseResolver rejectWithMessage(std::string message) {
  return [message = std::move(message)](jsi::Runtime &) {
    return message;
  };
}

} // namespace

JSI_PROPERTY_GETTER_IMPL(AudioDecodeStreamHostObject, sampleRate) {
  return {stream_->sampleRate()};
}

JSI_PROPERTY_GETTER_IMPL(AudioDecodeStreamHostObject, numberOfChannels) {
  return {stream_->numberOfChannels()};
}

JSI_PROPERTY_GETTER_IMPL(AudioDecodeStreamHostObject, duration) {
  return {stream_->duration()};
}

// Scheduling on the lane waits when its queue is full, and these run on the JS thread: a
// caller that requests more operations at once than the lane holds waits for the decoder.
JSI_HOST_FUNCTION_IMPL(AudioDecodeStreamHostObject, read) {
  if (promiseVendor_ == nullptr) {
    throw jsi::JSError(runtime, "Cannot read from a closed decode stream");
  }

  // Zero, which the stream rejects, for anything that is not a positive frame count.
  const double requested = args[0].getNumber();
  const auto frameCount =
      requested >= 1.0 ? static_cast<size_t>(std::min(requested, MAX_FRAME_COUNT)) : size_t{0};

  return promiseVendor_->createAsyncPromise([stream = stream_, frameCount]() -> PromiseResolver {
    auto result = stream->read(frameCount);
    if (result.is_err()) {
      return rejectWithMessage(result.unwrap_err());
    }

    return [buffer = result.unwrap()](jsi::Runtime &runtime) -> jsi::Value {
      if (buffer == nullptr) {
        return jsi::Value::null();
      }
      return AudioBufferHostObject::createJsObject(runtime, buffer);
    };
  });
}

JSI_HOST_FUNCTION_IMPL(AudioDecodeStreamHostObject, seek) {
  if (promiseVendor_ == nullptr) {
    throw jsi::JSError(runtime, "Cannot seek in a closed decode stream");
  }

  const auto seconds = args[0].getNumber();

  return promiseVendor_->createAsyncPromise([stream = stream_, seconds]() -> PromiseResolver {
    auto result = stream->seek(seconds);
    if (result.is_err()) {
      return rejectWithMessage(result.unwrap_err());
    }

    return [](jsi::Runtime &) {
      return jsi::Value::undefined();
    };
  });
}

JSI_HOST_FUNCTION_IMPL(AudioDecodeStreamHostObject, close) {
  if (lane_ == nullptr) {
    return jsi::Value::undefined();
  }

  // The reads and seeks still queued fail instead of running: the stream closes after the
  // operation in flight, not after all of them.
  stream_->stopAcceptingOperations();
  lane_->schedule([stream = stream_]() { stream->close(); });
  // Nothing runs on the lane after a close, so it is let go now rather than when the
  // collector reaches this object: a closed stream does not keep a worker thread. Its worker
  // runs the close, then stops.
  promiseVendor_.reset();
  lane_.reset();
  return jsi::Value::undefined();
}

} // namespace audioapi
