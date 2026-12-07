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
  // The target goes in before the bump: a daemon that sees the new sequence reads its target.
  seekTarget_.store(seconds);
  requestedSeekSeq_.fetch_add(1);
  wake();
}

bool SeekDecoderDaemon::isSeekPending() const {
  return requestedSeekSeq_.load() != resolvedSeekSeq_.load();
}

bool SeekDecoderDaemon::takeLandedSeek() {
  return seekLanded_.exchange(false);
}

void SeekDecoderDaemon::setLoop(bool loop) {
  loop_.store(loop);
}

void SeekDecoderDaemon::setIdle(bool idle) {
  idle_.store(idle);
  wake();
}

void SeekDecoderDaemon::requestStop() {
  daemonRunning_.store(false);
  wake();
}

void SeekDecoderDaemon::wake() {
  wakeSequence_.fetch_add(1);
  wakeSequence_.notify_one();
}

std::optional<SeekRequest> SeekDecoderDaemon::processPendingSeek() {
  const auto requestedSeq = requestedSeekSeq_.load();
  if (requestedSeq == resolvedSeekSeq_.load()) {
    return std::nullopt;
  }
  // A request landing after the sequence number was read may already have replaced the target: this
  // seek then goes to the newer target, and the gate stays set until the next pass repeats it.
  const SeekRequest latestReq = seekTarget_.load();

  const bool seekSucceeded = decoder_->isOpen() && decoder_->seekToTime(latestReq).is_ok();

  if (seekSucceeded) {
    // Drain stale pre-seek frames out of the pipe so old audio doesn't play
    DecoderData drop;
    while (frameReceiverForDrain_->try_receive(drop) == ResponseStatus::SUCCESS) {}
    seekLanded_.store(true);
  }

  // Released whatever the seek outcome, but only after the drain: the gate is what keeps the
  // audio thread off the frame receiver meanwhile.
  resolvedSeekSeq_.store(requestedSeq);

  return seekSucceeded ? std::optional{latestReq} : std::nullopt;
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
    data.timestamp = seekRequestAvailable ? *seekRequest : timestamp;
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
  if (loop_.load() && decoder_->seekToTime(0).is_ok()) {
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
    // Read before the running check and the seek check, so a stop, seek or start whose wake
    // lands anywhere in this pass ends the paused wait below at once instead of being missed.
    const auto wakeSeen = wakeSequence_.load();
    if (!daemonRunning_.load()) {
      break;
    }
    if (auto seekResult = processPendingSeek(); seekResult.has_value()) {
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
    } else if (idle_.load()) {
      // Nothing will consume frames: wait for start, a seek or stop.
      wakeSequence_.wait(wakeSeen);
    } else {
      std::this_thread::sleep_for(SLEEP_DURATION_ON_FULL);
    }
  }

  if (decoder_) {
    decoder_->close();
  }
}

} // namespace audioapi
