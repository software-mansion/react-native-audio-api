#include <audioapi/audiodata/StreamFormat.h>
#include <audioapi/core/inputs/AudioFileWriter.h>
#include <audioapi/encoding/AudioFileProperties.h>
#include <audioapi/encoding/RecordingFileName.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/utils/files/FileSystem.hpp>

#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace audioapi {

AudioFileWriter::AudioFileWriter(
    std::shared_ptr<EventCaller<AudioEvent::RECORDER_ERROR>> errorEvent,
    const std::shared_ptr<encoding::AudioFileProperties> &fileProperties,
    const std::shared_ptr<const encoding::PlatformFileBackend> &backend)
    : fileProperties_(fileProperties), backend_(backend), errorEvent_(std::move(errorEvent)) {}

AudioFileWriter::~AudioFileWriter() {
  isFileOpen_.store(false, std::memory_order_release);
  worker_.stop();
  currentEncoder_.reset();
}

Result<NoneType, std::string> AudioFileWriter::prepare(const StreamFormat &streamFormat) {
  {
    std::scoped_lock lock(fileMutex_);
    if (isSessionOpen_) {
      return Err("file already open");
    }

    sessionStem_ = encoding::recording_file_name::sessionStem(fileProperties_);
    sessionFilePaths_.clear();
    incompleteFiles_.clear();
    openedFileCount_ = 0;
    finishedFilesSizeMB_ = 0.0;
    finishedFilesDurationSec_ = 0.0;
  }

  return startNextFile(streamFormat).map([this] {
    std::scoped_lock lock(fileMutex_);
    isSessionOpen_ = true;
    return None;
  });
}

Result<ClosedSession, std::string> AudioFileWriter::finish() {
  {
    std::scoped_lock lock(fileMutex_);
    if (!isSessionOpen_) {
      return Err("file is not open");
    }
  }

  // A failure here lands in incompleteFiles_, like one from a format change or rotation that
  // finished an earlier file of the session; the session is reported either way.
  (void)finishCurrentFile();

  std::scoped_lock lock(fileMutex_);
  isSessionOpen_ = false;
  ClosedSession session{
      .filePaths = std::move(sessionFilePaths_),
      .sizeMB = finishedFilesSizeMB_,
      .durationSec = finishedFilesDurationSec_,
      .incompleteFiles = std::exchange(incompleteFiles_, {}),
  };
  sessionFilePaths_.clear();
  finishedFilesSizeMB_ = 0.0;
  finishedFilesDurationSec_ = 0.0;
  return Ok(std::move(session));
}

Result<NoneType, std::string> AudioFileWriter::reprepare(const StreamFormat &streamFormat) {
  if (!isFileOpen()) {
    return Err("file is not open");
  }
  if (streamFormat.layout.sampleRate <= 0 || streamFormat.layout.channelCount <= 0 ||
      streamFormat.maxFramesPerBuffer == 0) {
    return Err(
        "Invalid input format: sampleRate, channelCount and buffer size must be greater than 0");
  }

  worker_.stop();
  isFileOpen_.store(false, std::memory_order_release);

  Result<std::string, std::string> reprepareResult = Result<std::string, std::string>::Err("");
  {
    std::scoped_lock lock(fileMutex_);
    streamFormat_ = streamFormat;
    reprepareResult = changeCurrentFileInputFormat();
  }
  if (reprepareResult.is_err()) {
    // Nothing more can be encoded in the new format, so the file is finished as far as it got.
    (void)finishCurrentFile();
    return Err(reprepareResult.unwrap_err());
  }

  if (!worker_.start(streamFormat_)) {
    (void)finishCurrentFile();
    return Err("Failed to preallocate file writer buffers");
  }

  isFileOpen_.store(true, std::memory_order_release);
  return Ok(None);
}

Result<std::string, std::string> AudioFileWriter::startNextFile(const StreamFormat &streamFormat) {
  if (streamFormat.layout.sampleRate <= 0 || streamFormat.layout.channelCount <= 0 ||
      streamFormat.maxFramesPerBuffer == 0) {
    return Err(
        "Invalid input format: sampleRate, channelCount and buffer size must be greater than 0");
  }

  streamFormat_ = streamFormat;

  Result<std::string, std::string> openResult = Result<std::string, std::string>::Err("");
  {
    std::scoped_lock lock(fileMutex_);
    openResult = openNextFile();
  }
  if (openResult.is_err()) {
    return openResult;
  }

  if (!worker_.start(streamFormat_)) {
    rollbackFailedOpen();
    return Err("Failed to preallocate file writer buffers");
  }

  {
    std::scoped_lock lock(fileMutex_);
    sessionFilePaths_.push_back(openResult.unwrap());
  }
  isFileOpen_.store(true, std::memory_order_release);
  return openResult;
}

encoding::CloseEncoderResult AudioFileWriter::finishCurrentFile() {
  // Drains and joins the worker while the file still counts as open, so buffers already
  // queued are encoded rather than dropped. Must run without fileMutex_: the worker takes
  // it, and joining while holding it would deadlock.
  worker_.stop();
  isFileOpen_.store(false, std::memory_order_release);

  std::scoped_lock lock(fileMutex_);
  // Already finished by a failed format change, or by a rotation that could not open the next
  // file, possibly one the drain above just ran.
  if (currentEncoder_ == nullptr) {
    return encoding::CloseEncoderResult::Ok({0.0, 0.0});
  }

  auto closeResult = closeCurrentFile();

  if (closeResult.is_ok()) {
    addFinishedFile(closeResult.unwrap());
  }
  return closeResult;
}

std::string AudioFileWriter::fileStem(size_t fileNumber) const {
  if (rotatesFiles()) {
    return encoding::recording_file_name::segmentStem(sessionStem_, fileNumber);
  }

  return sessionStem_;
}

Result<std::string, std::string> AudioFileWriter::openNextFile() {
  auto encoderResult = encoding::openFileEncoder(
      *backend_, fileProperties_, fileStem(openedFileCount_ + 1), streamFormat_);
  if (encoderResult.is_err()) {
    return Err(std::move(encoderResult).unwrap_err());
  }

  currentEncoder_ = std::move(encoderResult).unwrap();
  ++openedFileCount_;
  writesSinceLastSizeCheck_ = 0;
  return Ok(currentEncoder_->getFilePath());
}

Result<std::string, std::string> AudioFileWriter::changeCurrentFileInputFormat() {
  if (currentEncoder_ == nullptr) {
    return Err("file is not open");
  }

  return currentEncoder_->changeInputFormat(streamFormat_)
      .map([this] { return currentEncoder_->getFilePath(); })
      .prefix_err("Failed to switch the recording to the new input format: ");
}

encoding::CloseEncoderResult AudioFileWriter::closeCurrentFile() {
  if (currentEncoder_ == nullptr) {
    return Err("file is not open");
  }

  const std::string &path = currentEncoder_->getFilePath();
  if (const auto &loss = currentEncoder_->getFormatChangeLoss(); !loss.empty()) {
    noteIncompleteFile(path, "Audio was lost at an input format change: " + loss);
  }

  // Closing resets the encoder's duration, so it is read first.
  const double durationSec = currentEncoder_->getEncodedDurationSeconds();
  auto closeResult = currentEncoder_->close();
  if (closeResult.is_err()) {
    // The file keeps what reached it, so it still counts toward the session.
    addFinishedFile(
        {static_cast<double>(file_system::fileSizeBytes(path)) / file_system::MB_IN_BYTES,
         durationSec});
    noteIncompleteFile(path, closeResult.unwrap_err());
  }
  currentEncoder_.reset();
  return closeResult;
}

void AudioFileWriter::noteIncompleteFile(const std::string &path, const std::string &error) {
  const bool alreadyNoted = std::ranges::any_of(
      incompleteFiles_, [&path](const IncompleteFile &file) { return file.path == path; });
  if (!alreadyNoted) {
    incompleteFiles_.push_back({.path = path, .error = error});
  }
}

void AudioFileWriter::addFinishedFile(const std::tuple<double, double> &finished) {
  finishedFilesSizeMB_ += std::get<0>(finished);
  finishedFilesDurationSec_ += std::get<1>(finished);
}

void AudioFileWriter::rollbackFailedOpen() {
  worker_.stop();

  std::scoped_lock lock(fileMutex_);
  if (currentEncoder_ != nullptr) {
    // Whatever the encoder reports about a file that is about to be deleted is of no use.
    (void)currentEncoder_->close();
    file_system::removeFile(currentEncoder_->getFilePath());
    currentEncoder_.reset();
  }
  isFileOpen_.store(false, std::memory_order_release);
}

Result<NoneType, std::string> AudioFileWriter::switchToNextFile() {
  return closeCurrentFile()
      .and_then([this](const std::tuple<double, double> &finished) {
        addFinishedFile(finished);
        return openNextFile();
      })
      .map([this](std::string path) {
        sessionFilePaths_.push_back(std::move(path));
        return None;
      })
      .inspect_err([this] {
        // Nothing more can be encoded, so stop the audio thread from queueing into a dead writer.
        isFileOpen_.store(false, std::memory_order_release);
      });
}

void AudioFileWriter::rotateIfFileOutgrowsCap() {
  if (!rotatesFiles()) {
    return;
  }

  Result<NoneType, std::string> rotated = Ok(None);
  {
    std::scoped_lock lock(fileMutex_);
    if (!isFileOpen() || currentEncoder_ == nullptr) {
      return;
    }
    if (++writesSinceLastSizeCheck_ < FILE_SIZE_CHECK_WRITE_INTERVAL) {
      return;
    }
    writesSinceLastSizeCheck_ = 0;

    if (currentEncoder_->getFileSizeBytes() <= fileProperties_->writer.rotateIntervalBytes) {
      return;
    }

    rotated = switchToNextFile();
  }

  // Reaches back into the outside world, so it does not run under the lock.
  if (rotated.is_err()) {
    invokeOnErrorCallback("Failed to start the next recording segment: " + rotated.unwrap_err());
  }
}

Result<NoneType, std::string> AudioFileWriter::consume(
    const AudioBuffer &frames,
    size_t numFrames) {
  if (isFileOpen()) {
    worker_.push(frames, numFrames);
  }
  return Ok(None);
}

void AudioFileWriter::runWriterTask(PendingFrames pending) {
  if (pending.buffer == nullptr) {
    return;
  }
  const auto numFrames = static_cast<int>(pending.numFrames);

  Result<NoneType, std::string> written = Ok(None);
  {
    std::scoped_lock lock(fileMutex_);
    if (isFileOpen() && currentEncoder_ != nullptr) {
      written = currentEncoder_->encode(*pending.buffer, numFrames)
                    .map([] { return None; })
                    .map_err([this](const std::string &error) {
                      const std::string &path = currentEncoder_->getFilePath();
                      noteIncompleteFile(path, error);
                      return "Failed to write audio data to file: " + path + " - " + error;
                    });
    }
  }

  // The error callback and a rotation below can take a while; returning the buffer first
  // keeps the audio thread from running out of pool slots meanwhile.
  pending.buffer.reset();

  if (written.is_err()) {
    invokeOnErrorCallback(written.unwrap_err());
    return;
  }
  rotateIfFileOutgrowsCap();
}

std::string AudioFileWriter::getFilePath() const {
  std::scoped_lock lock(fileMutex_);
  return currentEncoder_ != nullptr ? currentEncoder_->getFilePath() : std::string();
}

std::vector<std::string> AudioFileWriter::getSessionFilePaths() const {
  std::scoped_lock lock(fileMutex_);
  return sessionFilePaths_;
}

double AudioFileWriter::getCurrentDuration() const {
  std::scoped_lock lock(fileMutex_);
  const double currentFileDurationSec =
      currentEncoder_ != nullptr ? currentEncoder_->getEncodedDurationSeconds() : 0.0;
  return finishedFilesDurationSec_ + currentFileDurationSec;
}

size_t AudioFileWriter::getFileSizeBytes() const {
  std::scoped_lock lock(fileMutex_);
  return currentEncoder_ != nullptr ? currentEncoder_->getFileSizeBytes() : 0;
}

void AudioFileWriter::invokeOnErrorCallback(const std::string &message) {
  if (errorEvent_ != nullptr) {
    errorEvent_->dispatch(StringPayload{.name = "message", .reason = message});
  }
}

bool AudioFileWriter::isFileOpen() const {
  return isFileOpen_.load(std::memory_order_acquire);
}

bool AudioFileWriter::rotatesFiles() const {
  return fileProperties_->writer.rotateIntervalBytes > 0;
}

} // namespace audioapi
