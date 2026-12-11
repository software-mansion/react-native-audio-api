#include <audioapi/core/inputs/RecorderConsumers.h>

#include <audioapi/core/AudioConsumer.h>
#include <audioapi/core/inputs/AudioFileWriter.h>
#include <audioapi/encoding/AudioFileProperties.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/events/EventCaller.hpp>
#include <audioapi/utils/files/Path.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace audioapi {

RecorderConsumers::RecorderConsumers(
    std::shared_ptr<EventCaller<AudioEvent::RECORDER_ERROR>> errorEvent,
    const std::shared_ptr<const PlatformFileBackend> &fileBackend)
    : errorEvent_(std::move(errorEvent)), fileBackend_(fileBackend) {}

void RecorderConsumers::write(const float *const *channels, int numFrames) {
  worker_.push(channels, static_cast<size_t>(numFrames));
}

Result<NoneType, std::string> RecorderConsumers::prepare(const StreamFormat &format) {
  {
    std::scoped_lock lock(consumersMutex_);

    if (fileProperties_ != nullptr) {
      auto writer = std::make_shared<AudioFileWriter>(errorEvent_, fileProperties_, fileBackend_);
      auto fileResult = writer->prepare(format);
      if (fileResult.is_err()) {
        return Err("Failed to open file for writing: " + fileResult.unwrap_err());
      }
      consumers_.insert(consumers_.begin(), {.consumer = writer, .isPrepared = true});
      file_ = std::move(writer);
    }

    for (auto &listed : consumers_) {
      // The writer, prepared above.
      if (listed.isPrepared) {
        continue;
      }
      auto consumerResult = listed.consumer->prepare(format);
      if (consumerResult.is_err()) {
        return consumerResult;
      }
      listed.isPrepared = true;
    }
  }

  return startWorker(format);
}

Result<NoneType, std::string> RecorderConsumers::reprepare(const StreamFormat &format) {
  worker_.stop();

  std::string failures;
  const auto noteFailure = [&failures](const Result<NoneType, std::string> &result) {
    if (result.is_err()) {
      failures += (failures.empty() ? "" : "; ") + result.unwrap_err();
    }
  };

  {
    std::scoped_lock lock(consumersMutex_);

    for (auto &listed : consumers_) {
      if (!listed.isPrepared) {
        continue;
      }
      auto consumerResult = listed.consumer->reprepare(format);
      listed.isPrepared = consumerResult.is_ok();
      if (listed.consumer == file_) {
        consumerResult = std::move(consumerResult).map_err([](const std::string &error) {
          return "Failed to continue the recording in the new input format: " + error;
        });
      }
      noteFailure(consumerResult);
    }
  }

  noteFailure(startWorker(format));

  if (failures.empty()) {
    return Ok(None);
  }
  return Err(failures);
}

std::shared_ptr<AudioFileWriter> RecorderConsumers::detach() {
  worker_.stop();

  std::scoped_lock lock(consumersMutex_);
  unlist(file_);
  auto file = std::exchange(file_, nullptr);
  for (auto &listed : consumers_) {
    if (listed.isPrepared) {
      reportFailure(listed.consumer->close());
      listed.isPrepared = false;
    }
  }
  return file;
}

Result<FileInfo, std::string> RecorderConsumers::finalize(
    const std::shared_ptr<AudioFileWriter> &detached) {
  if (detached == nullptr) {
    return Ok(FileInfo{});
  }

  return detached->close()
      .map_err([](const std::string &error) { return "Failed to close file: " + error; })
      .map([&detached](NoneType) {
        // A successful close() always leaves an output, and nothing else holds this writer to
        // take it.
        const auto session = *detached->takeOutput();
        std::vector<std::string> fileUris;
        fileUris.reserve(session.filePaths.size());
        for (const auto &filePath : session.filePaths) {
          fileUris.push_back(path::toFileUrl(filePath));
        }
        std::vector<IncompleteFile> incompleteFiles;
        incompleteFiles.reserve(session.incompleteFiles.size());
        for (const auto &file : session.incompleteFiles) {
          incompleteFiles.push_back({.path = path::toFileUrl(file.path), .error = file.error});
        }
        return FileInfo{
            .paths = std::move(fileUris),
            .size = session.sizeMB,
            .duration = session.durationSec,
            .incompleteFiles = std::move(incompleteFiles),
        };
      });
}

Result<NoneType, std::string> RecorderConsumers::enableFile(
    std::shared_ptr<AudioFileProperties> properties) {
  if (properties == nullptr) {
    return Err("File output requires file properties");
  }
  return properties->validate()
      .and_then([this, &properties](NoneType) {
        return fileBackend_->resolveOutputSpec(properties->encoding.format)
            .map([](const EncoderOutputSpec &) { return None; });
      })
      .map([this, &properties](NoneType) {
        std::scoped_lock lock(consumersMutex_);
        fileProperties_ = std::move(properties);
        return None;
      });
}

std::shared_ptr<AudioFileWriter> RecorderConsumers::disableFile() {
  std::scoped_lock lock(consumersMutex_);
  fileProperties_ = nullptr;
  unlist(file_);
  return std::exchange(file_, nullptr);
}

Result<NoneType, std::string> RecorderConsumers::add(
    const std::shared_ptr<AudioConsumer> &consumer,
    const std::optional<StreamFormat> &currentFormat) {
  if (consumer == nullptr) {
    return Err("Recorder consumer is unavailable.");
  }

  std::scoped_lock lock(consumersMutex_);
  const bool isListed = std::ranges::any_of(consumers_, [&consumer](const ListedConsumer &listed) {
    return listed.consumer == consumer;
  });
  if (isListed) {
    return Err("Recorder consumer is already added.");
  }

  ListedConsumer listed{.consumer = consumer};
  if (currentFormat.has_value()) {
    auto prepareResult = consumer->prepare(*currentFormat);
    if (prepareResult.is_err()) {
      return prepareResult;
    }
    listed.isPrepared = true;
  }

  consumers_.push_back(std::move(listed));
  return Ok(None);
}

void RecorderConsumers::remove(const std::shared_ptr<AudioConsumer> &consumer) {
  std::optional<ListedConsumer> unlisted;
  {
    std::scoped_lock lock(consumersMutex_);
    unlisted = unlist(consumer);
  }

  // Unlisted, so the worker no longer reaches it.
  if (unlisted.has_value() && unlisted->isPrepared) {
    reportFailure(consumer->close());
  }
}

std::optional<RecorderConsumers::ListedConsumer> RecorderConsumers::unlist(
    const std::shared_ptr<AudioConsumer> &consumer) {
  auto listed = std::ranges::find(consumers_, consumer, &ListedConsumer::consumer);
  if (listed == consumers_.end()) {
    return std::nullopt;
  }
  auto entry = std::move(*listed);
  consumers_.erase(listed);
  return entry;
}

Result<NoneType, std::string> RecorderConsumers::startWorker(const StreamFormat &format) {
  if (!worker_.start(format)) {
    return Err("Failed to preallocate recorder consumer buffers");
  }
  return Ok(None);
}

void RecorderConsumers::deliver(PendingFrames pending) {
  if (pending.buffer == nullptr) {
    return;
  }

  std::scoped_lock lock(consumersMutex_);
  for (const auto &listed : consumers_) {
    if (listed.isPrepared) {
      reportFailure(listed.consumer->consume(*pending.buffer, pending.numFrames));
    }
  }
}

void RecorderConsumers::reportFailure(const Result<NoneType, std::string> &result) const {
  if (result.is_err() && errorEvent_ != nullptr) {
    errorEvent_->dispatch(StringPayload{.name = "message", .reason = result.unwrap_err()});
  }
}

} // namespace audioapi
