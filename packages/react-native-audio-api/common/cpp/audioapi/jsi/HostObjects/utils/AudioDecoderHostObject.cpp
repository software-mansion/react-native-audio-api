#include <audioapi/decoding/AudioDecodeStream.h>
#include <audioapi/decoding/AudioDecoding.h>
#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/jsi/HostObjects/sources/AudioBufferHostObject.h>
#include <audioapi/jsi/HostObjects/utils/AudioDecodeStreamHostObject.h>
#include <audioapi/jsi/HostObjects/utils/AudioDecoderHostObject.h>
#include <audioapi/jsi/JsiPromise.h>
#include <audioapi/jsi/JsiUtils.h>
#include <audioapi/utils/Result.hpp>
#include <audioapi/utils/files/Path.h>

#include <jsi/jsi.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace audioapi {
AudioDecoderHostObject::AudioDecoderHostObject(
    jsi::Runtime *runtime,
    const std::shared_ptr<JsThreadInvoker> &jsInvoker)
    : jsInvoker_(jsInvoker) {
  promiseVendor_ = std::make_shared<PromiseVendor>(runtime, jsInvoker);
  addFunctions(
      JSI_EXPORT_FUNCTION(AudioDecoderHostObject, decodeWithPCMInBase64),
      JSI_EXPORT_FUNCTION(AudioDecoderHostObject, decodeWithFilePath),
      JSI_EXPORT_FUNCTION(AudioDecoderHostObject, decodeWithMemoryBlock),
      JSI_EXPORT_FUNCTION(AudioDecoderHostObject, openStreamWithFilePath),
      JSI_EXPORT_FUNCTION(AudioDecoderHostObject, openStreamWithMemoryBlock));
}

namespace {

/// The opened stream as a JS value built on the JS thread: the HostObject's lane must be fed by
/// that thread only, and its promises need the JS-thread invoker.
Result<jsiutils::JsValueFactory, std::string> toDecodeStreamFactory(
    audiodecoding::AudioDecodeStream::OpenResult &&openResult,
    const std::shared_ptr<JsThreadInvoker> &jsInvoker) {
  return std::move(openResult)
      .map(
          [&jsInvoker](std::unique_ptr<audiodecoding::AudioDecodeStream> opened)
              -> jsiutils::JsValueFactory {
            return [stream = std::shared_ptr<audiodecoding::AudioDecodeStream>(std::move(opened)),
                    jsInvoker](jsi::Runtime &runtime) -> jsi::Value {
              return AudioDecodeStreamHostObject::createJsObject(
                  runtime,
                  std::make_shared<AudioDecodeStreamHostObject>(&runtime, jsInvoker, stream));
            };
          });
}

} // namespace

JSI_HOST_FUNCTION_IMPL(AudioDecoderHostObject, decodeWithMemoryBlock) {
  auto encoded = jsiutils::typedArrayElements<const uint8_t>(runtime, args[0]);

  auto sampleRate = static_cast<float>(args[1].getNumber());

  return promiseVendor_->createAsyncPromise(
      [bytes = decoding::EncodedBytes(encoded.begin(), encoded.end()), sampleRate] {
        return audiodecoding::decodeWithMemoryBlock(bytes.data(), bytes.size(), sampleRate);
      });
}

JSI_HOST_FUNCTION_IMPL(AudioDecoderHostObject, decodeWithFilePath) {
  auto sourcePath = path::fromFileUrl(args[0].getString(runtime).utf8(runtime));
  auto sampleRate = static_cast<float>(args[1].getNumber());

  return promiseVendor_->createAsyncPromise([sourcePath, sampleRate] {
    return audiodecoding::decodeWithFilePath(sourcePath, sampleRate);
  });
}

JSI_HOST_FUNCTION_IMPL(AudioDecoderHostObject, openStreamWithMemoryBlock) {
  auto arrayBuffer =
      args[0].getObject(runtime).getPropertyAsObject(runtime, "buffer").getArrayBuffer(runtime);
  const auto *data = arrayBuffer.data(runtime);
  const auto size = arrayBuffer.size(runtime);
  auto sampleRate = static_cast<float>(args[1].getNumber());

  // Copied here, on the JS thread: the caller may reuse its buffer as soon as this returns.
  // The copy is then handed over to the stream rather than copied again.
  return promiseVendor_->createAsyncPromise([bytes = decoding::EncodedBytes(data, data + size),
                                             sampleRate,
                                             jsInvoker = jsInvoker_]() mutable {
    return toDecodeStreamFactory(
        audiodecoding::AudioDecodeStream::openWithMemoryBlock(std::move(bytes), sampleRate),
        jsInvoker);
  });
}

JSI_HOST_FUNCTION_IMPL(AudioDecoderHostObject, openStreamWithFilePath) {
  auto sourcePath = path::fromFileUrl(args[0].getString(runtime).utf8(runtime));
  auto sampleRate = static_cast<float>(args[1].getNumber());

  return promiseVendor_->createAsyncPromise([sourcePath, sampleRate, jsInvoker = jsInvoker_] {
    return toDecodeStreamFactory(
        audiodecoding::AudioDecodeStream::openWithFilePath(sourcePath, sampleRate), jsInvoker);
  });
}

JSI_HOST_FUNCTION_IMPL(AudioDecoderHostObject, decodeWithPCMInBase64) {
  auto b64 = args[0].getString(runtime).utf8(runtime);
  auto inputSampleRate = static_cast<float>(args[1].getNumber());
  auto inputChannelCount = static_cast<int>(args[2].getNumber());
  auto interleaved = args[3].getBool();

  return promiseVendor_->createAsyncPromise([b64, inputSampleRate, inputChannelCount, interleaved] {
    return audiodecoding::decodeWithPCMInBase64(
        b64, inputSampleRate, inputChannelCount, interleaved);
  });
}

} // namespace audioapi
