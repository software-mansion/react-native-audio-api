#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/effects/PeriodicWave.h>
#include <audioapi/core/types/BiquadFilterType.h>
#include <audioapi/core/types/ChannelCountMode.h>
#include <audioapi/core/types/ChannelInterpretation.h>
#include <audioapi/core/types/OscillatorType.h>
#include <audioapi/core/types/OverSampleType.h>
#include <audioapi/core/types/PannerTypes.h>
#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/utils/Constants.h>

namespace audioapi {
struct AudioNodeOptions {
  int channelCount = DEFAULT_CHANNEL_COUNT;
  /// Number of channels the node emits. Unset means "same as `channelCount`",
  /// which is the right default for every node whose output follows its
  /// negotiated input layout.
  std::optional<int> outputChannelNumber;
  ChannelCountMode channelCountMode = ChannelCountMode::MAX;
  ChannelInterpretation channelInterpretation = ChannelInterpretation::SPEAKERS;
  int numberOfInputs = 1;
  int numberOfOutputs = 1;
  bool requiresTailProcessing = false;
};

struct AudioDestinationOptions : AudioNodeOptions {
  AudioDestinationOptions() {
    numberOfOutputs = 1;
    channelCountMode = ChannelCountMode::EXPLICIT;
  }

  explicit AudioDestinationOptions(int channels) : AudioDestinationOptions() {
    channelCount = channels;
  }
};

struct AudioScheduledSourceNodeOptions : AudioNodeOptions {
  AudioScheduledSourceNodeOptions() {
    numberOfInputs = 0;
  }

  explicit AudioScheduledSourceNodeOptions(AudioNodeOptions options) : AudioNodeOptions(options) {
    numberOfInputs = 0;
  }
};

/// Sources whose output is always a single channel (spec: OscillatorNode,
/// ConstantSourceNode).
struct MonoSourceNodeOptions : AudioScheduledSourceNodeOptions {
  static constexpr int kOutputChannelNumber = 1;

  MonoSourceNodeOptions() {
    outputChannelNumber = kOutputChannelNumber;
  }

  explicit MonoSourceNodeOptions(AudioNodeOptions options)
      : AudioScheduledSourceNodeOptions(options) {
    outputChannelNumber = kOutputChannelNumber;
  }
};

struct GainOptions : AudioNodeOptions {
  static constexpr float kDefaultGain = 1.0f;
  float gain = kDefaultGain;
};

struct StereoPannerOptions : AudioNodeOptions {
  static constexpr float kDefaultPan = 0.0f;
  float pan = kDefaultPan;

  StereoPannerOptions() {
    channelCountMode = ChannelCountMode::CLAMPED_MAX;
  }

  explicit StereoPannerOptions(AudioNodeOptions options) : AudioNodeOptions(options) {
    channelCountMode = ChannelCountMode::CLAMPED_MAX;
  }
};

struct PannerOptions : public AudioNodeOptions {
  static constexpr float kDefaultPosition = 0.0f;
  static constexpr float kDefaultOrientationX = 1.0f;
  static constexpr float kDefaultOrientationY = 0.0f;
  static constexpr float kDefaultOrientationZ = 0.0f;
  static constexpr double kDefaultRefDistance = 1.0;
  static constexpr double kDefaultMaxDistance = 10000.0;
  static constexpr double kDefaultRolloffFactor = 1.0;
  static constexpr double kDefaultConeAngle = 360.0;
  static constexpr double kDefaultConeOuterGain = 0.0;

  PanningModelType panningModel = PanningModelType::EqualPower;
  DistanceModelType distanceModel = DistanceModelType::Inverse;

  float positionX = kDefaultPosition;
  float positionY = kDefaultPosition;
  float positionZ = kDefaultPosition;

  float orientationX = kDefaultOrientationX;
  float orientationY = kDefaultOrientationY;
  float orientationZ = kDefaultOrientationZ;

  double refDistance = kDefaultRefDistance;
  double maxDistance = kDefaultMaxDistance;
  double rolloffFactor = kDefaultRolloffFactor;

  double coneInnerAngle = kDefaultConeAngle;
  double coneOuterAngle = kDefaultConeAngle;
  double coneOuterGain = kDefaultConeOuterGain;

  PannerOptions() {
    channelCountMode = ChannelCountMode::CLAMPED_MAX;
  }

  explicit PannerOptions(const AudioNodeOptions &options) : AudioNodeOptions(options) {
    channelCountMode = ChannelCountMode::CLAMPED_MAX;
  }
};

struct ConvolverOptions : AudioNodeOptions {
  bool disableNormalization = false;
  std::shared_ptr<const AudioBuffer> buffer = nullptr;

  ConvolverOptions() {
    requiresTailProcessing = true;
    channelCountMode = ChannelCountMode::CLAMPED_MAX;
  }

  explicit ConvolverOptions(AudioNodeOptions options) : AudioNodeOptions(options) {
    requiresTailProcessing = true;
    if (channelCountMode == ChannelCountMode::MAX) {
      channelCountMode = ChannelCountMode::CLAMPED_MAX;
    }
  }
};

struct ConstantSourceOptions : MonoSourceNodeOptions {
  static constexpr float kDefaultOffset = 1.0f;
  float offset = kDefaultOffset;

  using MonoSourceNodeOptions::MonoSourceNodeOptions;
};

struct AnalyserOptions : AudioNodeOptions {
  static constexpr int kDefaultFftSize = 2048;
  static constexpr float kDefaultMinDecibels = -100.0f;
  static constexpr float kDefaultMaxDecibels = -30.0f;
  static constexpr float kDefaultSmoothingTimeConstant = 0.8f;
  int fftSize = kDefaultFftSize;
  float minDecibels = kDefaultMinDecibels;
  float maxDecibels = kDefaultMaxDecibels;
  float smoothingTimeConstant = kDefaultSmoothingTimeConstant;
};

struct BiquadFilterOptions : AudioNodeOptions {
  static constexpr float kDefaultFrequency = 350.0f;
  static constexpr float kDefaultDetune = 0.0f;
  static constexpr float kDefaultQ = 1.0f;
  static constexpr float kDefaultGain = 0.0f;
  BiquadFilterType type = BiquadFilterType::LOWPASS;
  float frequency = kDefaultFrequency;
  float detune = kDefaultDetune;
  float Q = kDefaultQ;
  float gain = kDefaultGain;

  BiquadFilterOptions() {
    requiresTailProcessing = true;
  }

  explicit BiquadFilterOptions(AudioNodeOptions options) : AudioNodeOptions(options) {
    requiresTailProcessing = true;
  }
};

struct OscillatorOptions : MonoSourceNodeOptions {
  static constexpr float kDefaultFrequency = 440.0f;
  static constexpr float kDefaultDetune = 0.0f;
  std::shared_ptr<PeriodicWave> periodicWave = nullptr;
  float frequency = kDefaultFrequency;
  float detune = kDefaultDetune;
  OscillatorType type = OscillatorType::SINE;

  using MonoSourceNodeOptions::MonoSourceNodeOptions;
};

struct BaseAudioBufferSourceOptions : AudioScheduledSourceNodeOptions {
  static constexpr float kDefaultDetune = 0.0f;
  static constexpr float kDefaultPlaybackRate = 1.0f;
  bool pitchCorrection = false;
  float detune = kDefaultDetune;
  float playbackRate = kDefaultPlaybackRate;
  int onpositionchangedInterval = 100;
};

struct AudioBufferSourceOptions : BaseAudioBufferSourceOptions {
  /// Spec: with no buffer assigned the node emits one channel of silence.
  static constexpr size_t kDefaultOutputChannelNumber = 1;

  double loopStart = 0.0;
  double loopEnd = 0.0;
  bool loop = false;
  bool loopSkip = false;

  explicit AudioBufferSourceOptions(BaseAudioBufferSourceOptions options)
      : BaseAudioBufferSourceOptions(options) {
    outputChannelNumber = kDefaultOutputChannelNumber;
  }
};

struct StreamSourceOptions : AudioScheduledSourceNodeOptions {
  /// Its sample rate is the context's, filled in by the node.
  decoding::DecoderSource source;
  bool loop = false;
  float volume = 1.0f;
  float playbackRate = 1.0f;
  bool preservesPitch = true;
};

struct DelayOptions : AudioNodeOptions {
  static constexpr float kDefaultDelayTime = 0.0f;
  float maxDelayTime = 1.0f;
  float delayTime = kDefaultDelayTime;

  DelayOptions() {
    requiresTailProcessing = true;
  }

  explicit DelayOptions(AudioNodeOptions options) : AudioNodeOptions(options) {
    requiresTailProcessing = true;
  }
};

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
struct ChannelMergerOptions : AudioNodeOptions {
  ChannelMergerOptions() {
    numberOfInputs = 6;
    numberOfOutputs = 1;
    channelCount = 1;
    channelCountMode = ChannelCountMode::EXPLICIT;
    channelInterpretation = ChannelInterpretation::SPEAKERS;
  }
};

/// Per-input fan-in node for ChannelMerger (mono EXPLICIT / SPEAKERS).
struct ChannelMergerInputOptions : AudioNodeOptions {
  ChannelMergerInputOptions() {
    numberOfInputs = 1;
    numberOfOutputs = 1;
    channelCount = 1;
    channelCountMode = ChannelCountMode::EXPLICIT;
    channelInterpretation = ChannelInterpretation::SPEAKERS;
  }
};

/// Multi-channel output bus for ChannelMerger (EXPLICIT / DISCRETE).
struct ChannelMergerOutputOptions : AudioNodeOptions {
  explicit ChannelMergerOutputOptions(int numberOfChannels) {
    numberOfInputs = numberOfChannels;
    numberOfOutputs = 1;
    channelCount = numberOfChannels;
    channelCountMode = ChannelCountMode::EXPLICIT;
    channelInterpretation = ChannelInterpretation::DISCRETE;
  }
};

struct ChannelSplitterOptions : AudioNodeOptions {
  ChannelSplitterOptions() {
    numberOfInputs = 1;
    numberOfOutputs = 6;
    channelCount = 6;
    channelCountMode = ChannelCountMode::EXPLICIT;
    channelInterpretation = ChannelInterpretation::DISCRETE;
  }
};

/// Multi-channel input bus for ChannelSplitter (EXPLICIT / DISCRETE).
struct ChannelSplitterInputOptions : AudioNodeOptions {
  explicit ChannelSplitterInputOptions(int numberOfChannels) {
    numberOfInputs = 1;
    numberOfOutputs = numberOfChannels;
    channelCount = numberOfChannels;
    channelCountMode = ChannelCountMode::EXPLICIT;
    channelInterpretation = ChannelInterpretation::DISCRETE;
  }
};

/// Per-output fan-out node for ChannelSplitter (mono EXPLICIT / DISCRETE).
struct ChannelSplitterOutputOptions : AudioNodeOptions {
  ChannelSplitterOutputOptions() {
    numberOfInputs = 1;
    numberOfOutputs = 1;
    channelCount = 1;
    channelCountMode = ChannelCountMode::EXPLICIT;
    channelInterpretation = ChannelInterpretation::DISCRETE;
  }
};
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)

struct IIRFilterOptions : AudioNodeOptions {
  std::vector<float> feedforward;
  std::vector<float> feedback;

  IIRFilterOptions() {
    requiresTailProcessing = true;
  }

  explicit IIRFilterOptions(AudioNodeOptions options) : AudioNodeOptions(options) {
    requiresTailProcessing = true;
  }

  IIRFilterOptions(const std::vector<float> &ff, const std::vector<float> &fb)
      : feedforward(ff), feedback(fb) {
    requiresTailProcessing = true;
  }

  IIRFilterOptions(std::vector<float> &&ff, std::vector<float> &&fb)
      : feedforward(std::move(ff)), feedback(std::move(fb)) {
    requiresTailProcessing = true;
  }
};

struct WaveShaperOptions : AudioNodeOptions {
  std::shared_ptr<AudioArray> curve{nullptr};
  OverSampleType oversample = OverSampleType::OVERSAMPLE_NONE;
};

} // namespace audioapi
