#import <AVFoundation/AVFoundation.h>
#include <audioapi/core/AudioPlayer.hpp>
#include <audioapi/utils/Macros.h>

#include <mach/mach_time.h>

#include <cmath>
#include <cstring>

#include <audioapi/ios/core/IOSAudioPlayer.h>
#include <audioapi/ios/system/AudioAPIError.h>
#include <audioapi/ios/system/AudioEngine.h>
#include <audioapi/ios/system/AudioSessionManager.h>
#include <audioapi/utils/Constants.h>

#include <memory>
#include <optional>
#include <utility>

namespace audioapi {

namespace {

const mach_timebase_info_data_t kHostTimebase = [] {
  mach_timebase_info_data_t timebase{};
  mach_timebase_info(&timebase);
  return timebase;
}();

std::int64_t machTicksToNs(std::int64_t ticks)
{
  return static_cast<std::int64_t>(
      static_cast<__int128>(ticks) * kHostTimebase.numer / kHostTimebase.denom);
}

/// In frames of the session's own rate, which may differ from the context's.
int preferredIOBufferFramesFor(AudioContextLatencyHint latencyHint)
{
  switch (latencyHint) {
    case AudioContextLatencyHint::INTERACTIVE:
      return RENDER_QUANTUM_SIZE;
    case AudioContextLatencyHint::BALANCED:
      return 8 * RENDER_QUANTUM_SIZE;
    case AudioContextLatencyHint::PLAYBACK:
      return 32 * RENDER_QUANTUM_SIZE;
  }
  return RENDER_QUANTUM_SIZE;
}

void zeroOutput(AudioBufferList *outputData, int numFrames)
{
  for (UInt32 channel = 0; channel < outputData->mNumberBuffers; ++channel) {
    std::memset(
        outputData->mBuffers[channel].mData, 0, static_cast<size_t>(numFrames) * sizeof(float));
  }
}

} // namespace

IOSAudioPlayer::IOSAudioPlayer(
    const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
    float sampleRate,
    const std::shared_ptr<AudioThreadGate> &renderGate,
    const std::shared_ptr<StreamFailureReporter> &streamFailures,
    AudioContextLatencyHint latencyHint)
    : AudioPlayer(renderAudio, sampleRate, renderGate, streamFailures, latencyHint),
      preferredIOBufferFrames_(preferredIOBufferFramesFor(latencyHint))
{
  IOSAudioPlayer *player = this;
  // The engine keeps this block until the node is detached and may call it after the player is
  // gone, so it reaches the player only through a pass from its own copy of `renderGate_`.
  std::shared_ptr<AudioThreadGate> gate = renderGate_;
  renderBlock_ = ^OSStatus(
      BOOL * /*isSilence*/,
      const AudioTimeStamp *timestamp,
      AVAudioFrameCount frameCount,
      AudioBufferList *outputData) {
    if (outputData->mNumberBuffers != DEFAULT_CHANNEL_COUNT) {
      return kAudioServicesBadPropertySizeError;
    }

    const auto pass = gate->enter();
    if (!pass.isAdmitted()) {
      zeroOutput(outputData, static_cast<int>(frameCount));
      return kAudioServicesNoError;
    }

    player->deliverOutputBuffers(outputData, static_cast<int>(frameCount), timestamp);
    return kAudioServicesNoError;
  };
}

IOSAudioPlayer::~IOSAudioPlayer()
{
  cleanup();
}

void IOSAudioPlayer::deliverOutputBuffers(
    AudioBufferList *outputData,
    int numFrames,
    const AudioTimeStamp *timestamp)
{
  std::optional<OutputTime> time;
  if (timestamp != nullptr && (timestamp->mFlags & kAudioTimeStampHostTimeValid) != 0) {
    time = OutputTime{.hostTimeNs = machTicksToNs(static_cast<std::int64_t>(timestamp->mHostTime))};
  }

  renderOutput(
      numFrames,
      time,
      [outputData](const DSPAudioBuffer &source, int sourceStart, int outputStart, int frames) {
        for (int ch = 0; ch < DEFAULT_CHANNEL_COUNT; ++ch) {
          source[ch].copyTo(
              static_cast<float *>(outputData->mBuffers[ch].mData),
              sourceStart,
              outputStart,
              frames);
        }
      });
}

bool IOSAudioPlayer::start()
{
  // The engine is shared, so it may be running for another player while this one is detached.
  if (sourceNodeId_ != nil && isRunning()) {
    return true;
  }

  beginOutputGeneration();

  AudioEngine *audioEngine = [AudioEngine sharedInstance];
  AudioSessionManager *sessionManager = [AudioSessionManager sharedInstance];
  assert(audioEngine != nil);

  // AVAudioEngine adopts a new buffer duration only when it starts, so it is requested first.
  [sessionManager setPreferredIOBufferFrames:preferredIOBufferFrames_];

  NSError *activationError = nil;
  if (![sessionManager ensureActive:false error:&activationError]) {
    [sessionManager resetPreferredIOBufferFrames];
    [AudioAPIError fail:nil
                   with:[AudioAPIError errorWithCode:AudioAPIErrorCodeSessionActivationFailed
                                         systemError:activationError]];
    return false;
  }

  // AudioEngine allows us to attach and connect nodes at runtime but with few
  // limitations in this case if it is the first player and recorder started the
  // engine we need to restart. It can be optimized by tracking if we haven't
  // break rules of at runtime modifications from docs
  // https://developer.apple.com/documentation/avfaudio/avaudioengine?language=objc
  //
  // Currently we are restarting because we do not see any significant performance issue and case when
  // you will need to start and stop player very frequently
  [audioEngine stopIfNecessary];
  if (sourceNodeId_ == nil) {
    std::shared_ptr<StreamFailureReporter> streamFailures = streamFailures_;
    IOSAudioPlayer *player = this;
    OnOutputRecoveryFailedBlock onStreamFail = ^{
      streamFailures->report(
          [player] { return player->renderGate_->isArmed() && !player->isRunning(); });
    };
    sourceNodeId_ = [audioEngine attachSourceNodeWithRenderBlock:renderBlock_
                                                      sampleRate:sampleRate_
                                                    channelCount:DEFAULT_CHANNEL_COUNT
                                          onOutputRecoveryFailed:onStreamFail];
  }

  if (![audioEngine startIfNecessary:nil]) {
    // Leaves no source node attached.
    stop();
    return false;
  }

  return true;
}

void IOSAudioPlayer::stop()
{
  AudioEngine *audioEngine = [AudioEngine sharedInstance];
  if (audioEngine == nil) {
    return;
  }

  if (sourceNodeId_ != nil && [audioEngine detachSourceNodeWithId:sourceNodeId_]) {
    [[AudioSessionManager sharedInstance] resetPreferredIOBufferFrames];
  }
  sourceNodeId_ = nil;
  [audioEngine stopIfPossible];
}

bool IOSAudioPlayer::isRunning() const
{
  AudioEngine *audioEngine = [AudioEngine sharedInstance];

  return renderGate_->isArmed() && [audioEngine isEngineRunning] &&
      [audioEngine getState] == AudioEngineState::AudioEngineStateRunning;
}

void IOSAudioPlayer::cleanup()
{
  stop();
  renderBlock_ = nil;
}

double IOSAudioPlayer::getBaseLatency() const
{
  if (!isRunning()) {
    return 0.0;
  }

  return static_cast<double>(RENDER_QUANTUM_SIZE) / static_cast<double>(sampleRate_);
}

double IOSAudioPlayer::getOutputLatency() const
{
  if (!isRunning()) {
    return 0.0;
  }

  AudioSessionManager *sessionManager = [AudioSessionManager sharedInstance];
  return [sessionManager outputLatencySeconds] + [sessionManager ioBufferDurationSeconds];
}

std::optional<OutputPresentation> IOSAudioPlayer::getOutputPresentation()
{
  const auto anchor = latestOutputAnchor();
  if (!anchor) {
    return std::nullopt;
  }

  AudioSessionManager *sessionManager = [AudioSessionManager sharedInstance];
  const auto outputLatencyNs =
      static_cast<std::int64_t>(std::llround([sessionManager outputLatencySeconds] * 1e9));
  return OutputPresentation{
      .contextFrame = anchor->contextFrame,
      .presentationTimeNs = anchor->time.hostTimeNs + outputLatencyNs};
}

std::int64_t IOSAudioPlayer::presentationClockNowNs() const
{
  return machTicksToNs(static_cast<std::int64_t>(mach_absolute_time()));
}

std::shared_ptr<AudioPlayer> createPlatformAudioPlayer(
    const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
    float sampleRate,
    const std::shared_ptr<AudioThreadGate> &renderGate,
    const std::shared_ptr<StreamFailureReporter> &streamFailures,
    AudioContextLatencyHint latencyHint,
    AndroidOutputProfile /*outputProfile*/)
{
  return std::make_shared<IOSAudioPlayer>(
      renderAudio, sampleRate, renderGate, streamFailures, latencyHint);
}

} // namespace audioapi
