#include <audioapi/decoding/DecoderFactory.h>
#include <audioapi/decoding/DecodingDaemon.h>
#include <audioapi/utils/Constants.h>

#include <cstddef>
#include <memory>
#include <thread>
#include <utility>
#include <variant>

namespace audioapi::decoding {

DecodingDaemon::DecodingDaemon(DecodingDaemonOptions options)
    : DecodingDaemon(
          std::move(options),
          spsc::channel<DecodedChunk, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>(
              FRAME_CHANNEL_CAPACITY)) {}

DecodingDaemon::DecodingDaemon(
    DecodingDaemonOptions options,
    std::pair<FrameSender, FrameReceiver> frameChannel)
    : frameSender_(std::move(frameChannel.first)),
      frameReader_(std::move(frameChannel.second)),
      loop_(options.loop) {
  std::visit(
      [rate = static_cast<int>(options.contextSampleRate)](auto &source) {
        source.sampleRate = rate;
      },
      options.source);

  auto decoderResult = createDecoder(options.source);
  if (decoderResult.is_err()) {
    return;
  }

  decoder_ = std::move(decoderResult).unwrap();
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
      .isLive = decoder_->isLive()};

  interleaved_.resize(FRAMES_PER_CHUNK * static_cast<size_t>(channelCount));
  if (!pool_.allocate(FRAMES_PER_CHUNK, channelCount, info_.sampleRate)) {
    decoder_->close();
    decoder_.reset();
    return;
  }

  daemonThread_ = std::thread(&DecodingDaemon::threadFunction, this);
}

DecodingDaemon::~DecodingDaemon() {
  requestStop();
  if (daemonThread_.joinable()) {
    daemonThread_.join();
  }
}

bool DecodingDaemon::isOpen() const {
  return decoder_ != nullptr;
}

const DecodedStreamInfo &DecodingDaemon::info() const {
  return info_;
}

void DecodingDaemon::requestSeek(double seconds) {
  // The target goes in before the bump: a daemon that sees the new sequence reads its target.
  seekTarget_.store(seconds);
  requestedSeekSeq_.fetch_add(1);
  wake();
}

bool DecodingDaemon::isSeekPending() const {
  return requestedSeekSeq_.load() != resolvedSeekSeq_.load();
}

DecodedFrameReader *DecodingDaemon::tryGetReader() {
  if (isSeekPending()) {
    return nullptr;
  }
  if (seekSucceeded_.exchange(false)) {
    frameReader_.dropCurrentChunk();
  }
  if (frameReader_.takeRefillDue()) {
    wake();
  }
  return &frameReader_;
}

void DecodingDaemon::setLoop(bool loop) {
  loop_.store(loop);
}

void DecodingDaemon::requestStop() {
  daemonRunning_.store(false);
  wake();
}

void DecodingDaemon::wake() {
  wakeSequence_.fetch_add(1);
  wakeSequence_.notify_one();
}

bool DecodingDaemon::processPendingSeek() {
  const auto requestedSeq = requestedSeekSeq_.load();
  if (requestedSeq == resolvedSeekSeq_.load()) {
    return false;
  }
  // A request landing after the sequence number was read may already have replaced the target: this
  // seek then goes to the newer target, and the gate stays set until the next pass repeats it.
  const double latestTarget = seekTarget_.load();

  const bool seekSucceeded = decoder_->isOpen() && decoder_->seekToTime(latestTarget).is_ok();

  if (seekSucceeded) {
    // Drain stale pre-seek frames out of the pipe so old audio doesn't play
    frameReader_.dropQueuedChunks();
    seekSucceeded_.store(true);
    nextChunkType_ = ChunkType::SEEK_START;
    nextSeekPosition_ = latestTarget;
  }

  // Released whatever the seek outcome, but only after the drain: the gate is what keeps the
  // audio thread off the frame reader meanwhile.
  resolvedSeekSeq_.store(requestedSeq);

  return seekSucceeded;
}

bool DecodingDaemon::decodeNextChunk(DecodedChunk &data) {
  if (!decoder_ || !decoder_->isOpen()) {
    return false;
  }

  // Decode at a fixed rate into the pipeline. Playback speed is applied later by WSOLA/resampling
  // on the audio thread (same model as Chromium's AudioRendererAlgorithm buffer + FillBuffer).
  size_t framesRead = decoder_->readPcmFrames(interleaved_.data(), FRAMES_PER_CHUNK);

  if (framesRead == 0) {
    // Live streams have no true EOF — wait for the next segment instead of stopping.
    if (info_.isLive) {
      return false;
    }

    if (!loop_.load() || !decoder_->seekToTime(0).is_ok()) {
      data.size = 0;
      // A seek that landed on the end is sent first, as an empty chunk: the audio thread must drop
      // the audio it holds from before it instead of draining it. The next read sends the end.
      data.state = nextChunkType_ == ChunkType::SEEK_START ? ChunkType::SEEK_START
                                                           : ChunkType::END_OF_STREAM;
      data.seekPosition = nextSeekPosition_;
      nextChunkType_ = ChunkType::CONTINUOUS;
      return true;
    }

    if (nextChunkType_ == ChunkType::SEEK_START) {
      // The seek landed on the end of the file. Still a seek: the audio thread holds audio from
      // before it, which must not run on into this chunk.
      nextSeekPosition_ = 0.0;
    } else {
      nextChunkType_ = ChunkType::LOOP_START;
    }
    framesRead = decoder_->readPcmFrames(interleaved_.data(), FRAMES_PER_CHUNK);
    if (framesRead == 0) {
      return false;
    }
  }

  data.buffer = pool_.tryAcquire();
  data.buffer->deinterleaveFrom(interleaved_.data(), 0, framesRead);
  data.size = framesRead;
  data.state = std::exchange(nextChunkType_, ChunkType::CONTINUOUS);
  data.seekPosition = nextSeekPosition_;
  return true;
}

void DecodingDaemon::threadFunction() {
  DecodedChunk localData;
  bool hasPendingChunk = false;

  while (true) {
    // Read before the running check and the seek check, so a stop, seek or read whose wake
    // lands anywhere in this pass ends the wait below at once instead of being missed.
    const auto wakeSeen = wakeSequence_.load();
    if (!daemonRunning_.load()) {
      break;
    }
    if (processPendingSeek()) {
      hasPendingChunk = false;
    }

    if (!hasPendingChunk) {
      hasPendingChunk = decodeNextChunk(localData);
    }

    if (!hasPendingChunk) {
      std::this_thread::sleep_for(SLEEP_DURATION_ON_EMPTY);
      continue;
    }

    // A full channel leaves the chunk as it is, for the next try.
    // NOLINTNEXTLINE(bugprone-use-after-move)
    if (frameSender_.try_send(std::move(localData)) == spsc::ResponseStatus::SUCCESS) {
      hasPendingChunk = false;
    } else {
      // Full: wait until the audio thread has read half of it, a seek or stop.
      wakeSequence_.wait(wakeSeen);
    }
  }

  if (decoder_) {
    decoder_->close();
  }
}

} // namespace audioapi::decoding
