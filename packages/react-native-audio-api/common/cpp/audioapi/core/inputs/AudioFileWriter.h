#pragma once

#include <audioapi/audiodata/AudioBufferOffloader.hpp>
#include <audioapi/core/inputs/AudioConsumer.h>
#include <audioapi/core/inputs/FileInfo.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/encoding/AudioEncoder.h>
#include <audioapi/encoding/PlatformFileBackend.h>
#include <audioapi/events/EventCaller.hpp>
#include <audioapi/utils/Macros.h>
#include <audioapi/utils/Result.hpp>
#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace audioapi::encoding {
class AudioFileProperties;
} // namespace audioapi::encoding

namespace audioapi {

/// What a session wrote: the writer's output, taken with takeOutput() after close().
struct ClosedSession {
  /// Every file the session produced, in open order.
  std::vector<std::string> filePaths;
  double sizeMB = 0.0;
  double durationSec = 0.0;
  /// Files of @ref filePaths missing some audio: an encode that failed, audio a format change
  /// could not flush, or a close that did not finish the file cleanly. They stay, with whatever reached them.
  std::vector<IncompleteFile> incompleteFiles;
};

/// Writes a recording session to one file, or to a series of them when the properties rotate
/// files. Fed and repointed like any other consumer; once closed, its output is the session's
/// files.
class AudioFileWriter final : public ProducingAudioConsumer<ClosedSession> {
 public:
  /// Reports its errors through @p errorEvent, the recorder's.
  AudioFileWriter(
      std::shared_ptr<EventCaller<AudioEvent::RECORDER_ERROR>> errorEvent,
      const std::shared_ptr<encoding::AudioFileProperties> &fileProperties,
      const std::shared_ptr<const encoding::PlatformFileBackend> &backend =
          encoding::osFileBackend());
  ~AudioFileWriter() override;
  DELETE_COPY_AND_MOVE(AudioFileWriter);

  /// Opens the session's first file. @p streamFormat's maxFramesPerBuffer bounds a single
  /// consume(). Fails while a session is open, until close() ends it.
  Result<NoneType, std::string> prepare(const StreamFormat &streamFormat) override;

  /// Keeps the open file and re-points its encoder at @p streamFormat. Drains the worker first,
  /// so the caller must already have stopped feeding it in the old format. On failure the file is
  /// finished as far as it got.
  Result<NoneType, std::string> reprepare(const StreamFormat &streamFormat) override;

  /// Never blocks: queues the frames for the encoder's worker, dropping them when no pool slot
  /// is free. Encode and rotation errors happen on that worker, so they are reported as the
  /// recorder's error event from there and this always succeeds.
  Result<NoneType, std::string> consume(const AudioBuffer &frames, size_t numFrames) override;

  [[nodiscard]] std::string getFilePath() const;
  /// Every file the current session has opened so far, in open order.
  [[nodiscard]] std::vector<std::string> getSessionFilePaths() const;
  /// Across every file of the session.
  [[nodiscard]] double getCurrentDuration() const;
  [[nodiscard]] size_t getFileSizeBytes() const;

 protected:
  /// Ends the session and reports its files, with sizes and durations summed over them. A
  /// session whose current file a failed format change or rotation already finished is still
  /// reported, with the files it got to, and files missing some audio are listed in
  /// incompleteFiles. Fails only when no session is open.
  Result<ClosedSession, std::string> finish() override;

 private:
  /// Checking the file size costs a stat(), so only do it every Nth encoded buffer.
  static constexpr int FILE_SIZE_CHECK_WRITE_INTERVAL = 10;

  [[nodiscard]] bool isFileOpen() const;
  [[nodiscard]] bool rotatesFiles() const;

  /// With no worker running: also sizes the buffer pool and starts the worker.
  Result<std::string, std::string> startNextFile(const StreamFormat &streamFormat);
  /// JS thread. Joins the worker, then closes the current file into the session totals. Ok,
  /// adding nothing, when no file is left to close.
  encoding::CloseEncoderResult finishCurrentFile();

  /// @p fileNumber is 1-based. A rotated session numbers every file; one that is not has a
  /// single file under the plain stem.
  [[nodiscard]] std::string fileStem(size_t fileNumber) const;
  /// The caller must hold fileMutex_.
  Result<std::string, std::string> openNextFile();
  /// The caller must hold fileMutex_.
  Result<std::string, std::string> changeCurrentFileInputFormat();
  /// The caller must hold fileMutex_.
  encoding::CloseEncoderResult closeCurrentFile();
  /// The caller must hold fileMutex_. Keeps only the first error per file.
  void noteIncompleteFile(const std::string &path, const std::string &error);
  /// The caller must hold fileMutex_.
  void addFinishedFile(const std::tuple<double, double> &finished);
  /// Closes the current encoder and deletes its file, for a file that must not outlive a
  /// failed open.
  void rollbackFailedOpen();

  /// The caller must hold fileMutex_. On an error the writer takes no more audio.
  Result<NoneType, std::string> switchToNextFile();
  /// Worker thread, once per encoded buffer. Swaps the encoder underneath the running worker.
  void rotateIfFileOutgrowsCap();
  void invokeOnErrorCallback(const std::string &message);

  void runWriterTask(PendingFrames pending);

  std::shared_ptr<encoding::AudioFileProperties> fileProperties_;
  /// Declared before worker_, so the worker thread that calls into it is joined first.
  std::shared_ptr<const encoding::PlatformFileBackend> backend_;
  std::shared_ptr<EventCaller<AudioEvent::RECORDER_ERROR>> errorEvent_;

  std::atomic<bool> isFileOpen_{false};

  StreamFormat streamFormat_{};

  /// Guards the members below, which a rotation advances on the worker thread while the JS
  /// thread reads them. Never taken on the audio thread.
  mutable std::mutex fileMutex_;
  /// Open on the current file; nullptr between files, and after a rotation fails.
  std::unique_ptr<encoding::AudioEncoder> currentEncoder_;
  /// From a successful prepare() until close(): there is a session to report, even after a
  /// failed format change or rotation finished its current file.
  bool isSessionOpen_{false};
  std::string sessionStem_;
  std::vector<std::string> sessionFilePaths_;
  /// Files of the session missing some audio, until finish() reports them.
  std::vector<IncompleteFile> incompleteFiles_;
  size_t openedFileCount_{0};
  int writesSinceLastSizeCheck_{0};
  double finishedFilesSizeMB_{0.0};
  double finishedFilesDurationSec_{0.0};

  /// Carries audio-thread buffers in streamFormat_ to the encoder. Last, so its worker is joined
  /// before anything it calls into goes.
  AudioBufferOffloader worker_{
      [this](PendingFrames pending) { runWriterTask(std::move(pending)); }};
};

} // namespace audioapi
