#pragma once

#include <audioapi/audiodata/AudioBufferOffloader.hpp>
#include <audioapi/audiodata/StreamFormat.h>
#include <audioapi/core/inputs/AudioConsumer.h>
#include <audioapi/core/inputs/AudioFileWriter.h>
#include <audioapi/core/inputs/FileInfo.h>
#include <audioapi/events/AudioEvent.h>
#include <audioapi/utils/Macros.h>
#include <audioapi/utils/Result.hpp>

#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace audioapi::encoding {
class AudioFileProperties;
struct PlatformFileBackend;
} // namespace audioapi::encoding

namespace audioapi {

template <AudioEvent Event>
class EventCaller;

/// @brief What a recorder writes its frames to: one list of AudioConsumers, each prepared for the
/// stream format a session delivers and fed by one effects worker, so the audio thread only copies
/// a buffer into a pool slot and hands it on.
///
/// Added consumers stay across sessions and are closed by detach(). The session's file writer
/// (file_) is created at prepare() and leaves unclosed with detach(), for finalize().
///
/// Control calls are not synchronized with each other: the owner serializes them, and disarms its
/// input before prepare(), reprepare() and detach(), the only calls that start or stop the worker.
/// write() runs on the audio thread alongside the rest and never blocks.
class RecorderConsumers final {
 public:
  /// Writes files through @p fileBackend. The file writer's errors and every failed consume() of a
  /// listed consumer are reported through @p errorEvent.
  RecorderConsumers(
      std::shared_ptr<EventCaller<AudioEvent::RECORDER_ERROR>> errorEvent,
      const std::shared_ptr<const encoding::PlatformFileBackend> &fileBackend);
  DELETE_COPY_AND_MOVE(RecorderConsumers);

  /// Audio thread. @p channels holds one pointer per channel of the prepared format, each to
  /// @p numFrames float32 samples, valid only for the call. A buffer that finds no free pool slot
  /// reaches no consumer.
  void write(const float *const *channels, int numFrames);

  /// A session starts delivering @p format: prepares a new file writer when the file is enabled
  /// and lists it first, then prepares every listed consumer, then starts the worker. Stops at the first consumer that fails,
  /// leaving the ones before it prepared; detach() closes them again.
  Result<NoneType, std::string> prepare(const StreamFormat &format);

  /// The session now delivers @p format. The worker first hands every queued buffer of the old
  /// format to the consumers; then every prepared consumer is reprepared.
  /// Every one is attempted, so none is left prepared for the old format: one that fails stays
  /// off until the next prepare(). Returns the failures, joined.
  Result<NoneType, std::string> reprepare(const StreamFormat &format);

  /// The session ended: the worker hands on what it holds and stops, the writer leaves the list
  /// unclosed, with this session's file, and the consumers left are closed and stay listed for the
  /// next prepare().
  std::shared_ptr<AudioFileWriter> detach();

  /// Closes what detach() or disableFile() handed over. Run with no recorder mutex held: closing
  /// the writer joins its worker thread. The file URIs are collected only after that join, once a
  /// rotation in flight has reported its file.
  static Result<FileInfo, std::string> finalize(const std::shared_ptr<AudioFileWriter> &detached);

  /// Takes effect at the next prepare(). Fails on properties this platform cannot write.
  Result<NoneType, std::string> enableFile(
      std::shared_ptr<encoding::AudioFileProperties> properties);
  /// Takes effect at once: unlists the writer and hands it over, with the file it has open, for
  /// finalize().
  /// Buffers still queued for the worker are not written to it.
  std::shared_ptr<AudioFileWriter> disableFile();

  /// With @p currentFormat, a session is running and @p consumer is prepared for it at once; one
  /// that cannot be prepared, or is listed already, is not added.
  Result<NoneType, std::string> add(
      const std::shared_ptr<AudioConsumer> &consumer,
      const std::optional<StreamFormat> &currentFormat);
  /// Closes @p consumer if it was prepared. Not listed: nothing happens.
  void remove(const std::shared_ptr<AudioConsumer> &consumer);

 private:
  struct ListedConsumer {
    std::shared_ptr<AudioConsumer> consumer;
    bool isPrepared = false;
  };

  /// Takes @p consumer out of the list and returns its entry; empty when not listed. The caller
  /// holds consumersMutex_.
  std::optional<ListedConsumer> unlist(const std::shared_ptr<AudioConsumer> &consumer);
  Result<NoneType, std::string> startWorker(const StreamFormat &format);
  /// Worker thread.
  void deliver(PendingFrames pending);
  /// Reports a consumer's failed consume() or close() as the recorder's error event.
  void reportFailure(const Result<NoneType, std::string> &result) const;

  /// Guards the members below between control calls and the worker; never taken on the audio
  /// thread.
  std::mutex consumersMutex_;
  /// What the next session's file is written with; null while the file is disabled.
  std::shared_ptr<encoding::AudioFileProperties> fileProperties_;
  /// The session's writer, the first entry of consumers_; empty without a session or with the file
  /// disabled.
  std::shared_ptr<AudioFileWriter> file_;
  std::vector<ListedConsumer> consumers_;

  std::shared_ptr<EventCaller<AudioEvent::RECORDER_ERROR>> errorEvent_;
  std::shared_ptr<const encoding::PlatformFileBackend> fileBackend_;

  /// Runs only while a session is prepared; started and stopped only while the input is disarmed.
  /// Last, so its worker is joined before the consumers it delivers to go.
  AudioBufferOffloader worker_{[this](PendingFrames pending) { deliver(std::move(pending)); }};
};

} // namespace audioapi
