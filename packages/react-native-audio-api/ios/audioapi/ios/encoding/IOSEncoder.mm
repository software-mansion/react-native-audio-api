#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <Foundation/Foundation.h>

#include <audioapi/encoding/AudioFileProperties.h>
#include <audioapi/encoding/EncoderOutputSpec.h>
#include <audioapi/encoding/PlatformEncoder.h>
#include <audioapi/encoding/utils/ChannelRemixer.h>
#include <audioapi/ios/encoding/IOSEncoder.h>
#include <audioapi/ios/utils/WaveChannelOrder.h>
#include <audioapi/utils/files/FileSystem.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <audioapi/utils/Constants.h>

// NOLINTBEGIN
namespace audioapi::ios::encoding {

struct IOSEncoderState {
  NSURL *fileURL = nil;
  AVAudioFile *audioFile = nil;
  AVAudioFormat *inputFormat = nil;
  AVAudioConverter *converter = nil;
  AVAudioPCMBuffer *converterOutputBuffer = nil;
  size_t maxInputFrames = 0;
  /// Brings the input to the file's channel count before the converter, which then only
  /// converts the sample rate and sample format.
  audioapi::encoding::ChannelRemixer remixer;
  /// Backing store for an AudioBufferList with one buffer per converted channel. encode() points
  /// it at the planar frames and wraps it in a no-copy AVAudioPCMBuffer.
  std::vector<uint8_t> inputBufferListStorage;

  AudioBufferList *inputBufferList()
  {
    return reinterpret_cast<AudioBufferList *>(inputBufferListStorage.data());
  }
};

static AudioFormatID audioFormatIdForCodec(audioapi::encoding::AudioCodec codec)
{
  switch (codec) {
    case audioapi::encoding::AudioCodec::PCM:
      return kAudioFormatLinearPCM;
    case audioapi::encoding::AudioCodec::AAC:
      return kAudioFormatMPEG4AAC;
    case audioapi::encoding::AudioCodec::ALAC:
      return kAudioFormatAppleLossless;
    case audioapi::encoding::AudioCodec::FLAC:
      return kAudioFormatFLAC;
    case audioapi::encoding::AudioCodec::ULAW:
      return kAudioFormatULaw;
    case audioapi::encoding::AudioCodec::ALAW:
      return kAudioFormatALaw;
    default:
      return kAudioFormatLinearPCM;
  }
}

static AVAudioQuality avAudioQualityFor(
    audioapi::encoding::AudioFileProperties::IOSAudioQuality quality)
{
  switch (quality) {
    case audioapi::encoding::AudioFileProperties::IOSAudioQuality::Min:
      return AVAudioQualityMin;
    case audioapi::encoding::AudioFileProperties::IOSAudioQuality::Low:
      return AVAudioQualityLow;
    case audioapi::encoding::AudioFileProperties::IOSAudioQuality::High:
      return AVAudioQualityHigh;
    case audioapi::encoding::AudioFileProperties::IOSAudioQuality::Max:
      return AVAudioQualityMax;
    case audioapi::encoding::AudioFileProperties::IOSAudioQuality::Medium:
    default:
      return AVAudioQualityMedium;
  }
}

static NSInteger bitsForBitDepth(audioapi::encoding::AudioFileProperties::BitDepth bitDepth)
{
  switch (bitDepth) {
    case audioapi::encoding::AudioFileProperties::BitDepth::Bit16:
      return 16;
    case audioapi::encoding::AudioFileProperties::BitDepth::Bit24:
      return 24;
    case audioapi::encoding::AudioFileProperties::BitDepth::Bit32:
    default:
      return 32;
  }
}

/// A PCM -> AAC converter for `layout`, or nullptr when the AAC encoder does not support that
/// sample rate and channel count. The caller disposes it.
static AudioConverterRef newAacConverter(const AudioLayout &layout)
{
  AudioStreamBasicDescription pcmFormat = {};
  pcmFormat.mSampleRate = layout.sampleRate;
  pcmFormat.mFormatID = kAudioFormatLinearPCM;
  pcmFormat.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
  pcmFormat.mChannelsPerFrame = static_cast<UInt32>(layout.channelCount);
  pcmFormat.mBitsPerChannel = 32;
  pcmFormat.mFramesPerPacket = 1;
  pcmFormat.mBytesPerFrame = sizeof(float) * pcmFormat.mChannelsPerFrame;
  pcmFormat.mBytesPerPacket = pcmFormat.mBytesPerFrame;

  AudioStreamBasicDescription aacFormat = {};
  aacFormat.mSampleRate = layout.sampleRate;
  aacFormat.mFormatID = kAudioFormatMPEG4AAC;
  aacFormat.mChannelsPerFrame = static_cast<UInt32>(layout.channelCount);

  AudioConverterRef converter = nullptr;
  if (AudioConverterNew(&pcmFormat, &aacFormat, &converter) != noErr) {
    return nullptr;
  }
  return converter;
}

/// The AAC encoder accepts only a sample-rate- and channel-dependent set of bit rates and fails to
/// open the file otherwise; returns the accepted one closest to `requested`. open() has already
/// rejected layouts the encoder does not support.
static size_t nearestSupportedAacBitRate(const AudioLayout &layout, size_t requested)
{
  AudioConverterRef converter = newAacConverter(layout);
  if (converter == nullptr) {
    return requested;
  }

  UInt32 size = 0;
  std::vector<AudioValueRange> supportedRanges;
  if (AudioConverterGetPropertyInfo(
          converter, kAudioConverterApplicableEncodeBitRates, &size, nullptr) == noErr) {
    supportedRanges.resize(size / sizeof(AudioValueRange));
    // GetPropertyInfo reports room for more ranges than GetProperty fills; the unfilled
    // {0, 0} ranges would otherwise map low requests to a bit rate of 0.
    if (AudioConverterGetProperty(
            converter, kAudioConverterApplicableEncodeBitRates, &size, supportedRanges.data()) ==
        noErr) {
      supportedRanges.resize(size / sizeof(AudioValueRange));
    } else {
      supportedRanges.clear();
    }
  }
  AudioConverterDispose(converter);

  auto nearest = static_cast<double>(requested);
  double nearestDistance = std::numeric_limits<double>::infinity();
  for (const AudioValueRange &range : supportedRanges) {
    double candidate = std::clamp(static_cast<double>(requested), range.mMinimum, range.mMaximum);
    double distance = std::abs(candidate - static_cast<double>(requested));
    if (distance < nearestDistance) {
      nearest = candidate;
      nearestDistance = distance;
    }
  }
  return static_cast<size_t>(nearest);
}

/// Converts until the converter wants more input than `inputBlock` gives, writing every output
/// buffer. One call can fill the output buffer before the input is used up (HaveData); stopping
/// there would leave the converter reading the rest later, after encode() reused that memory.
static Result<NoneType, std::string> convertAndWrite(
    IOSEncoderState &state,
    AVAudioConverterInputBlock inputBlock)
{
  while (true) {
    NSError *error = nil;
    const AVAudioConverterOutputStatus status =
        [state.converter convertToBuffer:state.converterOutputBuffer
                                   error:&error
                      withInputFromBlock:inputBlock];
    if (status == AVAudioConverterOutputStatus_Error || error != nil) {
      return Err(
          std::string("Error during audio conversion: ") +
          (error != nil ? [[error debugDescription] UTF8String] : "unknown"));
    }
    if (state.converterOutputBuffer.frameLength == 0) {
      return Ok(None);
    }
    [state.audioFile writeFromBuffer:state.converterOutputBuffer error:&error];
    if (error != nil) {
      return Err(
          std::string("Error writing audio data to file: ") +
          [[error debugDescription] UTF8String]);
    }
    if (status != AVAudioConverterOutputStatus_HaveData) {
      return Ok(None);
    }
  }
}

/// Room for what one input block converts to. convertAndWrite() loops on a full buffer, so this
/// only sets how many writes a block takes.
static AVAudioPCMBuffer *makeConverterOutputBuffer(
    AVAudioFile *audioFile,
    const AudioLayout &fileLayout,
    const StreamFormat &inputFormat)
{
  const double frames = static_cast<double>(inputFormat.maxFramesPerBuffer);
  const double capacity =
      std::max(frames, std::ceil(fileLayout.sampleRate / inputFormat.layout.sampleRate * frames));
  return [[AVAudioPCMBuffer alloc] initWithPCMFormat:[audioFile processingFormat]
                                       frameCapacity:static_cast<AVAudioFrameCount>(capacity)];
}

static AVAudioChannelLayout *inputChannelLayout(int channelCount)
{
  const AudioChannelLayoutTag tag = waveLayoutTag(channelCount);
  return tag != 0 ? [AVAudioChannelLayout layoutWithLayoutTag:tag] : nil;
}

/// The speakers of @p tag, in label order; empty when Core Audio cannot describe it.
static std::vector<AudioChannelLabel> speakersOf(AudioChannelLayoutTag tag)
{
  UInt32 size = 0;
  if (AudioFormatGetPropertyInfo(
          kAudioFormatProperty_ChannelLayoutForTag, sizeof(tag), &tag, &size) != noErr) {
    return {};
  }
  std::vector<uint8_t> storage(size);
  auto *layout = reinterpret_cast<AudioChannelLayout *>(storage.data());
  if (AudioFormatGetProperty(
          kAudioFormatProperty_ChannelLayoutForTag, sizeof(tag), &tag, &size, layout) != noErr) {
    return {};
  }
  std::vector<AudioChannelLabel> speakers;
  for (UInt32 index = 0; index < layout->mNumberChannelDescriptions; ++index) {
    speakers.push_back(layout->mChannelDescriptions[index].mChannelLabel);
  }
  std::ranges::sort(speakers);
  return speakers;
}

/// The layout the AAC or ALAC encoder writes for the input's speakers. Both take only their own
/// orders (ALAC declares its one per channel count whatever the settings ask for), so this asks
/// the encoder which layouts it takes and picks one holding the same speakers. Nil when none does,
/// as for ALAC's 4 and 8 channels: C L R Cs, and 7.1 with a front-center pair.
static AVAudioChannelLayout *encoderChannelLayout(int channelCount, AudioFormatID formatId)
{
  AudioStreamBasicDescription format = {};
  format.mFormatID = formatId;
  format.mChannelsPerFrame = static_cast<UInt32>(channelCount);
  UInt32 size = 0;
  if (AudioFormatGetPropertyInfo(
          kAudioFormatProperty_AvailableEncodeChannelLayoutTags, sizeof(format), &format, &size) !=
      noErr) {
    return nil;
  }
  std::vector<AudioChannelLayoutTag> tags(size / sizeof(AudioChannelLayoutTag));
  if (AudioFormatGetProperty(
          kAudioFormatProperty_AvailableEncodeChannelLayoutTags,
          sizeof(format),
          &format,
          &size,
          tags.data()) != noErr) {
    return nil;
  }

  const auto inputSpeakers = speakersOf(waveLayoutTag(channelCount));
  for (AudioChannelLayoutTag tag : tags) {
    if (AudioChannelLayoutTag_GetNumberOfChannels(tag) == static_cast<UInt32>(channelCount) &&
        speakersOf(tag) == inputSpeakers) {
      return [AVAudioChannelLayout layoutWithLayoutTag:tag];
    }
  }
  return nil;
}

/// The file's layout, into which the converter reorders the input's channels. Nil for mono and
/// stereo, and for an ALAC file that cannot hold the input's speakers.
static AVAudioChannelLayout *fileChannelLayout(
    int channelCount,
    audioapi::encoding::AudioCodec codec)
{
  if (channelCount <= 2 ||
      (codec != audioapi::encoding::AudioCodec::AAC &&
       codec != audioapi::encoding::AudioCodec::ALAC)) {
    return inputChannelLayout(channelCount);
  }
  return encoderChannelLayout(channelCount, audioFormatIdForCodec(codec));
}

static NSDictionary *buildFileSettings(
    const audioapi::encoding::EncoderSettings &encoderSettings,
    const audioapi::encoding::EncoderOutputSpec &outputSpec)
{
  AudioFormatID formatId = audioFormatIdForCodec(outputSpec.codec);
  NSMutableDictionary *settings = [NSMutableDictionary dictionary];

  settings[AVFormatIDKey] = @(formatId);
  settings[AVSampleRateKey] = @(encoderSettings.fileLayout.sampleRate);
  settings[AVNumberOfChannelsKey] = @(encoderSettings.fileLayout.channelCount);
  // AVFoundation refuses more than 2 channels without a layout.
  AVAudioChannelLayout *channelLayout =
      fileChannelLayout(encoderSettings.fileLayout.channelCount, outputSpec.codec);
  if (channelLayout != nil) {
    // A tag-only layout ends before the channel descriptions sizeof(AudioChannelLayout) counts.
    const AudioChannelLayout *layout = channelLayout.layout;
    const size_t layoutSize = offsetof(AudioChannelLayout, mChannelDescriptions) +
        layout->mNumberChannelDescriptions * sizeof(AudioChannelDescription);
    settings[AVChannelLayoutKey] = [NSData dataWithBytes:layout length:layoutSize];
  }
  settings[AVEncoderAudioQualityKey] =
      @(avAudioQualityFor(encoderSettings.encoding.iosAudioQuality));

  if (formatId == kAudioFormatMPEG4AAC && encoderSettings.encoding.bitRate > 0) {
    size_t requestedBitRate = encoderSettings.encoding.bitRate;
    size_t bitRate = nearestSupportedAacBitRate(encoderSettings.fileLayout, requestedBitRate);
    if (bitRate != requestedBitRate) {
      NSLog(
          @"[RNAudioApi] AAC bit rate %zu not supported at %.0f Hz with %d channel(s), using %zu",
          requestedBitRate,
          static_cast<double>(encoderSettings.fileLayout.sampleRate),
          encoderSettings.fileLayout.channelCount,
          bitRate);
    }
    settings[AVEncoderBitRateKey] = @(bitRate);
  }

  if (formatId == kAudioFormatLinearPCM) {
    NSInteger bitDepth = bitsForBitDepth(encoderSettings.encoding.bitDepth);
    settings[AVLinearPCMBitDepthKey] = @(bitDepth);
    settings[AVLinearPCMIsFloatKey] = @(bitDepth == 32);
    settings[AVLinearPCMIsBigEndianKey] = @(NO);
    settings[AVLinearPCMIsNonInterleaved] = @(NO);
  }

  // The ALAC encoder takes the source bit depth from this hint, and writes 32-bit without it.
  if (formatId == kAudioFormatAppleLossless) {
    settings[AVEncoderBitDepthHintKey] = @(bitsForBitDepth(encoderSettings.encoding.bitDepth));
  }

  // FLAC is always 24-bit at the default compression level here: AVAudioFile has no setting
  // for either, only an ExtAudioFile writer could set them.

  return settings;
}

IOSEncoder::IOSEncoder(const audioapi::encoding::EncoderSettings &settings)
    : audioapi::encoding::AudioEncoder(settings), state_(std::make_unique<IOSEncoderState>())
{
}

IOSEncoder::~IOSEncoder()
{
  @autoreleasepool {
    state_->audioFile = nil;
    state_->converter = nil;
    state_->converterOutputBuffer = nil;
    state_->inputFormat = nil;
    state_->fileURL = nil;
  }
}

audioapi::encoding::OpenEncoderResult IOSEncoder::open(
    const StreamFormat &inputFormat,
    const audioapi::encoding::EncoderOutputSpec &outputSpec,
    const std::string &filePath)
{
  @autoreleasepool {
    if (isOpen()) {
      return Err("Encoder already open");
    }
    if (inputFormat.layout.sampleRate <= 0 || inputFormat.layout.channelCount <= 0) {
      return Err("Invalid input format: sampleRate and channelCount must be greater than 0");
    }
    if (settings_.fileLayout.sampleRate <= 0 || settings_.fileLayout.channelCount <= 0) {
      return Err("Invalid encoder settings: sampleRate and channelCount must be greater than 0");
    }

    const int fileChannelCount = settings_.fileLayout.channelCount;
    if (fileChannelCount > 2 && fileChannelLayout(fileChannelCount, outputSpec.codec) == nil) {
      return Err(
          std::string("The ") + toString(outputSpec.codec) + " encoder has no " +
          std::to_string(fileChannelCount) +
          "-channel layout with the input's speakers; use another channel count or format");
    }

    outputSpec_ = outputSpec;
    filePath_ = filePath;
    resetEncodedDuration();

    // AVAudioFile opens such a file but then fails every write.
    if (audioFormatIdForCodec(outputSpec.codec) == kAudioFormatMPEG4AAC) {
      AudioConverterRef aacConverter = newAacConverter(settings_.fileLayout);
      if (aacConverter == nullptr) {
        return Err(
            "AAC does not support " + std::to_string(std::lround(settings_.fileLayout.sampleRate)) +
            " Hz with " + std::to_string(settings_.fileLayout.channelCount) + " channel(s)");
      }
      AudioConverterDispose(aacConverter);
    }

    state_->fileURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:filePath.c_str()]];

    // encode() receives planar float32, so the processing format is planar too: the frames are
    // handed over without a copy
    NSError *error = nil;
    NSDictionary *settings = buildFileSettings(settings_, outputSpec);
    state_->audioFile = [[AVAudioFile alloc] initForWriting:state_->fileURL
                                                   settings:settings
                                               commonFormat:AVAudioPCMFormatFloat32
                                                interleaved:NO
                                                      error:&error];
    if (error != nil || state_->audioFile == nil) {
      // A failed initForWriting can still have created the file.
      state_->audioFile = nil;
      file_system::removeFile(filePath);
      return Err(
          std::string("Error creating audio file for writing: ") +
          (error != nil ? [[error debugDescription] UTF8String] : "unknown"));
    }

    return prepareConversionPipeline(inputFormat)
        .inspect_err([this] {
          releaseConversionPipeline();
          state_->audioFile = nil;
          file_system::removeFile(filePath_);
        })
        .map([this] {
          markOpen();
          return filePath_;
        });
  }
}

audioapi::encoding::OpenEncoderResult IOSEncoder::reprepareInput(const StreamFormat &inputFormat)
{
  @autoreleasepool {
    if (!isOpen() || state_->audioFile == nil) {
      return Err("Encoder is not open");
    }
    if (inputFormat.layout.sampleRate <= 0 || inputFormat.layout.channelCount <= 0) {
      return Err("Invalid input format: sampleRate and channelCount must be greater than 0");
    }

    // The converter takes remixed input, already in the file's channel count, and depends only on
    // the input sample rate. A channel-count or block-size change keeps it, so the stream goes on
    // without a seam; only the remixer and the output buffer, sized per block, are rebuilt.
    if (inputFormat.layout.sampleRate == state_->inputFormat.sampleRate) {
      if (inputFormat.layout.channelCount > MAX_CHANNEL_COUNT) {
        return Err("Channel count exceeds MAX_CHANNEL_COUNT");
      }
      AVAudioPCMBuffer *outputBuffer =
          makeConverterOutputBuffer(state_->audioFile, settings_.fileLayout, inputFormat);
      if (outputBuffer == nil) {
        return Err("Failed to allocate converter buffers");
      }
      inputFormat_ = inputFormat;
      state_->maxInputFrames = inputFormat.maxFramesPerBuffer;
      state_->remixer = audioapi::encoding::ChannelRemixer(
          inputFormat.layout.channelCount,
          settings_.fileLayout.channelCount,
          std::max<size_t>(inputFormat.maxFramesPerBuffer, 1),
          inputFormat.layout.sampleRate);
      state_->converterOutputBuffer = outputBuffer;
      return Ok(filePath_);
    }

    // The file's settings come from the encoder settings, not the input, so it stays open and the recording
    // is not split; only the converter, which is built for the input, is rebuilt. Replacing it would drop
    // the frames it still holds back.
    auto drainResult = drainConverter();
    if (drainResult.is_err()) {
      noteFormatChangeLoss(drainResult.unwrap_err());
      return Err(drainResult.unwrap_err());
    }
    releaseConversionPipeline();

    return prepareConversionPipeline(inputFormat)
        .inspect_err([this] { releaseConversionPipeline(); })
        .map([this] { return filePath_; });
  }
}

Result<NoneType, std::string> IOSEncoder::prepareConversionPipeline(const StreamFormat &inputFormat)
{
  @autoreleasepool {
    const AudioLayout &inputLayout = inputFormat.layout;
    if (inputLayout.channelCount > MAX_CHANNEL_COUNT) {
      return Err("Channel count exceeds MAX_CHANNEL_COUNT");
    }
    inputFormat_ = inputFormat;
    state_->maxInputFrames = inputFormat.maxFramesPerBuffer;
    state_->remixer = audioapi::encoding::ChannelRemixer(
        inputLayout.channelCount,
        settings_.fileLayout.channelCount,
        std::max<size_t>(inputFormat.maxFramesPerBuffer, 1),
        inputLayout.sampleRate);
    const int convertedChannelCount = state_->remixer.outputChannelCount();

    state_->inputBufferListStorage.assign(
        offsetof(AudioBufferList, mBuffers) +
            static_cast<size_t>(convertedChannelCount) * sizeof(::AudioBuffer),
        0);

    // Above 2 channels AVAudioFormat needs a layout, which also lets the converter reorder the
    // channels into the file's.
    AVAudioChannelLayout *channelLayout = inputChannelLayout(convertedChannelCount);
    state_->inputFormat = channelLayout != nil
        ? [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatFloat32
                                           sampleRate:inputLayout.sampleRate
                                          interleaved:NO
                                        channelLayout:channelLayout]
        : [[AVAudioFormat alloc]
              initWithCommonFormat:AVAudioPCMFormatFloat32
                        sampleRate:inputLayout.sampleRate
                          channels:static_cast<AVAudioChannelCount>(convertedChannelCount)
                       interleaved:NO];
    if (state_->inputFormat == nil) {
      return Err("Failed to build input AVAudioFormat");
    }

    state_->converter =
        [[AVAudioConverter alloc] initFromFormat:state_->inputFormat
                                        toFormat:[state_->audioFile processingFormat]];
    if (state_->converter == nil) {
      return Err("Failed to create AVAudioConverter");
    }
    state_->converter.sampleRateConverterAlgorithm = AVSampleRateConverterAlgorithm_Normal;
    state_->converter.sampleRateConverterQuality = AVAudioQualityMax;
    // Normal assumes silence before the first frame, so output starts with the input instead of a
    // latency's worth of zeros; drainConverter() then flushes the matching tail.
    state_->converter.primeMethod = AVAudioConverterPrimeMethod_Normal;

    state_->converterOutputBuffer =
        makeConverterOutputBuffer(state_->audioFile, settings_.fileLayout, inputFormat);
    if (state_->converterOutputBuffer == nil) {
      return Err("Failed to allocate converter buffers");
    }

    return Ok(None);
  }
}

Result<NoneType, std::string> IOSEncoder::drainConverter()
{
  if (state_->converter == nil) {
    return Ok(None);
  }
  AVAudioConverterInputBlock endOfStream = ^AVAudioBuffer *_Nullable(
      AVAudioPacketCount inNumberOfPackets, AVAudioConverterInputStatus *outStatus)
  {
    *outStatus = AVAudioConverterInputStatus_EndOfStream;
    return nil;
  };
  return convertAndWrite(*state_, endOfStream);
}

void IOSEncoder::releaseConversionPipeline()
{
  state_->converter = nil;
  state_->converterOutputBuffer = nil;
  state_->inputFormat = nil;
  state_->maxInputFrames = 0;
  state_->remixer = audioapi::encoding::ChannelRemixer();
  state_->inputBufferListStorage.clear();
}

audioapi::encoding::EncodeResult IOSEncoder::encode(const AudioBuffer &input, int numFrames)
{
  if (!isOpen() || state_->audioFile == nil) {
    return Err("Encoder is not open");
  }
  if (numFrames <= 0) {
    return Err("Invalid encode input");
  }
  if (static_cast<size_t>(numFrames) > state_->maxInputFrames) {
    return Err("Encode input exceeds the buffer size declared at open()");
  }

  @autoreleasepool {
    NSError *error = nil;

    const auto frames = static_cast<size_t>(numFrames);
    const int convertedChannelCount = state_->remixer.outputChannelCount();
    const AudioBuffer &converted = state_->remixer.remix(input, frames);

    // Wrap the planar frames in place: the buffer list points at them for the duration of this
    // call and AVAudioPCMBuffer reads through it without copying.
    AudioBufferList *bufferList = state_->inputBufferList();
    bufferList->mNumberBuffers = static_cast<UInt32>(convertedChannelCount);
    for (int channel = 0; channel < convertedChannelCount; ++channel) {
      bufferList->mBuffers[channel].mNumberChannels = 1;
      bufferList->mBuffers[channel].mDataByteSize = static_cast<UInt32>(frames * sizeof(float));
      bufferList->mBuffers[channel].mData = converted.getChannel(channel)->begin();
    }
    AVAudioPCMBuffer *inputBuffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:state_->inputFormat
                                                               bufferListNoCopy:bufferList
                                                                    deallocator:nil];
    if (inputBuffer == nil) {
      return Err("Failed to wrap encode input");
    }

    AVAudioFormat *fileFormat = [state_->audioFile processingFormat];
    // An AAC file orders its channels differently from the input above 2 channels.
    const bool channelOrdersMatch = state_->inputFormat.channelLayout == nil ||
        [state_->inputFormat.channelLayout isEqual:fileFormat.channelLayout];
    const bool formatsMatch = state_->inputFormat.sampleRate == fileFormat.sampleRate &&
        state_->inputFormat.channelCount == fileFormat.channelCount &&
        state_->inputFormat.isInterleaved == fileFormat.isInterleaved && channelOrdersMatch;

    if (formatsMatch) {
      [state_->audioFile writeFromBuffer:inputBuffer error:&error];
      if (error != nil) {
        return Err(
            std::string("Error writing audio data to file: ") +
            [[error debugDescription] UTF8String]);
      }
      addEncodedFrames(static_cast<size_t>(numFrames));
      return Ok(static_cast<size_t>(numFrames));
    }

    __block BOOL handedOff = NO;
    AVAudioConverterInputBlock inputBlock = ^AVAudioBuffer *_Nullable(
        AVAudioPacketCount inNumberOfPackets, AVAudioConverterInputStatus *outStatus)
    {
      if (handedOff) {
        *outStatus = AVAudioConverterInputStatus_NoDataNow;
        return nil;
      }
      handedOff = YES;
      *outStatus = AVAudioConverterInputStatus_HaveData;
      return inputBuffer;
    };

    return convertAndWrite(*state_, inputBlock).map([this, frames] {
      addEncodedFrames(frames);
      return frames;
    });
  }
}

audioapi::encoding::CloseEncoderResult IOSEncoder::close()
{
  @autoreleasepool {
    if (!isOpen() || state_->audioFile == nil) {
      return Err("Encoder is not open");
    }
    markClosed();

    auto drainResult = drainConverter();

    // AVAudioFile finalizes the file on deallocation.
    state_->audioFile = nil;
    state_->converter = nil;
    state_->converterOutputBuffer = nil;
    state_->inputFormat = nil;
    state_->remixer = audioapi::encoding::ChannelRemixer();
    state_->inputBufferListStorage.clear();

    const double durationSeconds = getEncodedDurationSeconds();
    const double fileSizeMB = static_cast<double>(getFileSizeBytes()) / file_system::MB_IN_BYTES;

    state_->fileURL = nil;
    resetEncodedDuration();

    return std::move(drainResult).map([&] { return std::make_tuple(fileSizeMB, durationSeconds); });
  }
}

size_t IOSEncoder::getFileSizeBytes() const
{
  @autoreleasepool {
    if (state_->fileURL == nil) {
      return 0;
    }
    NSError *error = nil;
    NSDictionary *attrs =
        [[NSFileManager defaultManager] attributesOfItemAtPath:[state_->fileURL path] error:&error];
    if (error != nil || attrs == nil) {
      return 0;
    }
    return static_cast<size_t>([attrs fileSize]);
  }
}

} // namespace audioapi::ios::encoding

namespace audioapi::encoding {

std::unique_ptr<AudioEncoder> createPlatformEncoder(const EncoderSettings &settings)
{
  return std::make_unique<ios::encoding::IOSEncoder>(settings);
}

std::span<const AudioFileProperties::FileFormat> platformEncoderFormats()
{
  static constexpr std::array FORMATS = {
      AudioFileProperties::FileFormat::WAV,
      AudioFileProperties::FileFormat::CAF,
      AudioFileProperties::FileFormat::AIFF,
      AudioFileProperties::FileFormat::M4A,
      AudioFileProperties::FileFormat::ALAC,
      AudioFileProperties::FileFormat::FLAC,
      AudioFileProperties::FileFormat::ULAW,
      AudioFileProperties::FileFormat::ALAW,
      AudioFileProperties::FileFormat::ADTS,
  };
  return FORMATS;
}

} // namespace audioapi::encoding
// NOLINTEND
