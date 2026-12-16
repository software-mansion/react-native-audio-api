#include <audioapi/core/utils/Constants.h>
#include <audioapi/decoding/DecoderFactory.h>
#include <audioapi/decoding/SeekDecoderDaemon.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

namespace audioapi {

SeekDecoderDaemon::SeekDecoderDaemon(const SeekDecoderDaemonOptions &options)
    : SeekDecoderDaemon(
          options,
          channels::spsc::channel<DecoderData, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>(
              FRAME_CHANNEL_CAPACITY)) {}

SeekDecoderDaemon::SeekDecoderDaemon(
    const SeekDecoderDaemonOptions &options,
    std::pair<FrameSender, FrameReceiver> frameChannel)
    : frameSender_(std::move(frameChannel.first)),
      frameReader_(std::move(frameChannel.second)),
      loop_(options.loop) {
  auto decoderResult = decoding::createDecoder(options.source);
  if (decoderResult.is_err()) {
    return;
  }

  decoder_ = std::move(decoderResult).unwrap();
  // DecoderData holds at most MAX_CHANNEL_COUNT channels, and the decoder writes as many as the
  // file has.
  const int channelCount = decoder_->outputChannels();
  if (channelCount <= 0 || channelCount > MAX_CHANNEL_COUNT) {
    decoder_->close();
    decoder_.reset();
    return;
  }

  info_ = DecodedStreamInfo{
      .channelCount = channelCount,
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

bool SeekDecoderDaemon::prepareRead() {
  if (isSeekPending()) {
    return false;
  }
  if (seekSucceeded_.exchange(false)) {
    frameReader_.discard();
  }
  return true;
}

std::optional<StreamState> SeekDecoderDaemon::peekState() {
  return frameReader_.peekState();
}

double SeekDecoderDaemon::acknowledgeDiscontinuity() {
  return frameReader_.acknowledgeDiscontinuity();
}

size_t
SeekDecoderDaemon::read(DSPAudioBuffer &destination, size_t destinationOffset, size_t frameCount) {
  return frameReader_.read(destination, destinationOffset, frameCount);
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

std::optional<double> SeekDecoderDaemon::processPendingSeek() {
  const auto requestedSeq = requestedSeekSeq_.load();
  if (requestedSeq == resolvedSeekSeq_.load()) {
    return std::nullopt;
  }
  // A request landing after the sequence number was read may already have replaced the target: this
  // seek then goes to the newer target, and the gate stays set until the next pass repeats it.
  const double latestTarget = seekTarget_.load();

  const bool seekSucceeded = decoder_->isOpen() && decoder_->seekToTime(latestTarget).is_ok();

  if (seekSucceeded) {
    // Drain stale pre-seek frames out of the pipe so old audio doesn't play
    frameReader_.drainQueued();
    seekSucceeded_.store(true);
  }

  // Released whatever the seek outcome, but only after the drain: the gate is what keeps the
  // audio thread off the frame reader meanwhile.
  resolvedSeekSeq_.store(requestedSeq);

  return seekSucceeded ? std::optional{latestTarget} : std::nullopt;
}

bool SeekDecoderDaemon::decodeNextChunk(DecoderData &data, std::optional<double> seekTarget) {
  if (!decoder_ || !decoder_->isOpen()) {
    return false;
  }

  const auto markChunk = [&data, seekTarget](double timestamp) {
    // After seeks mark the chunk as discontinuous with the target seek time
    data.state = seekTarget.has_value() ? StreamState::DISCONTINUOUS : StreamState::PLAYING;
    data.timestamp = seekTarget.value_or(timestamp);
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
  std::optional<double> unmarkedSeek;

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
