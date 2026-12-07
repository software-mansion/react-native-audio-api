#include <audioapi/decoding/DecoderFactory.h>
#include <audioapi/decoding/SeekDecoderDaemon.h>

#include <memory>
#include <thread>
#include <utility>

namespace audioapi {

SeekDecoderDaemon::SeekDecoderDaemon(
    const SeekDecoderDaemonOptions &options,
    FrameSender frameSender,
    std::shared_ptr<FrameReceiver> frameReceiver)
    : frameSender_(std::move(frameSender)),
      frameReceiverForDrain_(std::move(frameReceiver)),
      loop_(options.loop) {
  auto [commandSender, commandReceiver] =
      channels::spsc::channel<SeekRequest, COMMAND_OVERFLOW_STRATEGY, COMMAND_WAIT_STRATEGY>(
          COMMAND_CHANNEL_CAPACITY);
  commandSender_ = std::move(commandSender);
  commandReceiver_ = std::move(commandReceiver);

  auto decoderResult = decoding::createDecoder(options.source);
  if (decoderResult.is_err()) {
    return;
  }

  decoder_ = std::move(decoderResult).unwrap();
  info_ = DecodedStreamInfo{
      .channelCount = decoder_->outputChannels(),
      .sampleRate = static_cast<float>(decoder_->outputSampleRate()),
      .duration = decoder_->getDurationInSeconds(),
      .isHlsStreaming = decoder_->isHlsStreaming()};

  daemonThread_ = std::thread(&SeekDecoderDaemon::threadFunction, this);
}

SeekDecoderDaemon::~SeekDecoderDaemon() {
  requestStop();
  if (daemonThread_.joinable()) {
    daemonThread_.join();
  }
}

bool SeekDecoderDaemon::isOpen() const {
  return decoder_ != nullptr;
}

const DecodedStreamInfo &SeekDecoderDaemon::info() const {
  return info_;
}

void SeekDecoderDaemon::requestSeek(double seconds) {
  pendingSeeks_.fetch_add(1, std::memory_order_acq_rel);
  commandSender_.send(SeekRequest{.seconds = seconds});
  wake();
}

bool SeekDecoderDaemon::isSeekPending() const {
  return pendingSeeks_.load(std::memory_order_acquire) > 0;
}

bool SeekDecoderDaemon::takeLandedSeek() {
  return seekLanded_.exchange(false, std::memory_order_acq_rel);
}

void SeekDecoderDaemon::setLoop(bool loop) {
  loop_.store(loop, std::memory_order_release);
}

void SeekDecoderDaemon::setIdle(bool idle) {
  idle_.store(idle, std::memory_order_release);
  wake();
}

void SeekDecoderDaemon::requestStop() {
  daemonRunning_.store(false, std::memory_order_release);
  wake();
}

void SeekDecoderDaemon::wake() {
  wakeSequence_.fetch_add(1, std::memory_order_release);
  wakeSequence_.notify_one();
}

std::optional<SeekRequest> SeekDecoderDaemon::processSeekCommands() {
  SeekRequest seekReq;
  std::optional<SeekRequest> latestReq;
  int drainedCount = 0;

  // Fast-drain the command SPSC pipe to grab ONLY the final target position
  while (commandReceiver_.try_receive(seekReq) == ResponseStatus::SUCCESS) {
    latestReq = seekReq;
    drainedCount++;
  }

  if (!latestReq.has_value()) {
    return std::nullopt;
  }

  const bool seekSucceeded = decoder_->isOpen() && decoder_->seekToTime(latestReq->seconds).is_ok();

  if (seekSucceeded) {
    // Drain stale pre-seek frames out of the pipe so old audio doesn't play
    DecoderData drop;
    while (frameReceiverForDrain_->try_receive(drop) == ResponseStatus::SUCCESS) {}
    seekLanded_.store(true, std::memory_order_release);
  }

  // Released whatever the seek outcome, as the commands are consumed either way, but only after
  // the drain: the gate is what keeps the audio thread off the frame receiver meanwhile.
  pendingSeeks_.fetch_sub(drainedCount, std::memory_order_release);

  return seekSucceeded ? latestReq : std::nullopt;
}

bool SeekDecoderDaemon::decodeNextChunk(
    DecoderData &data,
    const std::optional<SeekRequest> &seekRequest) {
  if (!decoder_ || !decoder_->isOpen()) {
    return false;
  }

  const auto markChunk = [&data, &seekRequest](double timestamp) {
    // After seeks mark the chunk as discontinuous with the target seek time
    const auto seekRequestAvailable = seekRequest.has_value();
    data.state = seekRequestAvailable ? StreamState::DISCONTINUOUS : StreamState::PLAYING;
    data.timestamp = seekRequestAvailable ? seekRequest->seconds : timestamp;
  };

  // Decode at a fixed rate into the pipeline. Playback speed is applied later by WSOLA/resampling
  // on the audio thread (same model as Chromium's AudioRendererAlgorithm buffer + FillBuffer).
  size_t framesRead =
      decoder_->readPcmFrames(data.interleavedBuffer.data(), DecoderData::MAX_FRAMES);

  if (framesRead > 0) {
    data.size = framesRead;
    markChunk(decoder_->getCurrentPositionInSeconds());
    return true;
  }

  // HLS live streams have no true EOF — wait for the next segment instead of stopping.
  if (info_.isHlsStreaming) {
    return false;
  }

  // If loop is enabled and we hit EOF, attempt to seek back to the start and read again
  if (loop_.load(std::memory_order_acquire) && decoder_->seekToTime(0).is_ok()) {
    data.state = StreamState::DISCONTINUOUS;
    data.timestamp = 0.0;
    data.size = decoder_->readPcmFrames(data.interleavedBuffer.data(), DecoderData::MAX_FRAMES);
    return true;
  }

  // EOF reached without loop - end of stream
  data.size = 0;
  data.state = StreamState::END_OF_STREAM;
  return true;
}

void SeekDecoderDaemon::threadFunction() {
  DecoderData localData;
  bool hasPendingChunk = false;
  // Kept until a chunk carries it: an HLS read can come back empty right after the seek.
  std::optional<SeekRequest> unmarkedSeek;

  while (true) {
    // Read before the running check and the command drain, so a stop, seek or start whose wake
    // lands anywhere in this pass ends the paused wait below at once instead of being missed.
    const auto wakeSeen = wakeSequence_.load(std::memory_order_acquire);
    if (!daemonRunning_.load(std::memory_order_acquire)) {
      break;
    }
    if (auto seekResult = processSeekCommands(); seekResult.has_value()) {
      hasPendingChunk = false;
      unmarkedSeek = seekResult;
    }

    if (!hasPendingChunk) {
      hasPendingChunk = decodeNextChunk(localData, unmarkedSeek);
      if (hasPendingChunk) {
        unmarkedSeek.reset();
      }
    }

    if (!hasPendingChunk) {
      if (info_.isHlsStreaming) {
        std::this_thread::sleep_for(SLEEP_DURATION_ON_FULL);
      }
      continue;
    }

    if (frameSender_.try_send(localData) == ResponseStatus::SUCCESS) {
      hasPendingChunk = false;
    } else if (idle_.load(std::memory_order_acquire)) {
      // Nothing will consume frames: wait for start, a seek or stop.
      wakeSequence_.wait(wakeSeen, std::memory_order_acquire);
    } else {
      std::this_thread::sleep_for(SLEEP_DURATION_ON_FULL);
    }
  }

  if (decoder_) {
    decoder_->close();
  }
}

} // namespace audioapi
