#include <audioapi/HostObjects/utils/JsEnumParser.h>
#include <string>

namespace audioapi::js_enum_parser {

// NOLINTBEGIN(readability-braces-around-statements)

BiquadFilterType filterTypeFromString(const std::string &type) {
  if (type == "lowpass")
    return BiquadFilterType::LOWPASS;
  if (type == "highpass")
    return BiquadFilterType::HIGHPASS;
  if (type == "bandpass")
    return BiquadFilterType::BANDPASS;
  if (type == "lowshelf")
    return BiquadFilterType::LOWSHELF;
  if (type == "highshelf")
    return BiquadFilterType::HIGHSHELF;
  if (type == "peaking")
    return BiquadFilterType::PEAKING;
  if (type == "notch")
    return BiquadFilterType::NOTCH;
  if (type == "allpass")
    return BiquadFilterType::ALLPASS;

  throw std::invalid_argument("Invalid filter type: " + type);
}

std::string filterTypeToString(BiquadFilterType type) {
  switch (type) {
    case BiquadFilterType::LOWPASS:
      return "lowpass";
    case BiquadFilterType::HIGHPASS:
      return "highpass";
    case BiquadFilterType::BANDPASS:
      return "bandpass";
    case BiquadFilterType::LOWSHELF:
      return "lowshelf";
    case BiquadFilterType::HIGHSHELF:
      return "highshelf";
    case BiquadFilterType::PEAKING:
      return "peaking";
    case BiquadFilterType::NOTCH:
      return "notch";
    case BiquadFilterType::ALLPASS:
      return "allpass";
    default:
      throw std::invalid_argument("Unknown filter type");
  }
}

AudioContextLatencyHint latencyHintFromString(const std::string &hint) {
  if (hint == "balanced")
    return AudioContextLatencyHint::BALANCED;
  if (hint == "playback")
    return AudioContextLatencyHint::PLAYBACK;

  return AudioContextLatencyHint::INTERACTIVE;
}

AndroidOutputProfile androidOutputProfileFromString(const std::string &profile) {
  if (profile == "game")
    return AndroidOutputProfile::Game;
  if (profile == "voiceCommunication")
    return AndroidOutputProfile::VoiceCommunication;

  return AndroidOutputProfile::Media;
}

OverSampleType overSampleTypeFromString(const std::string &type) {
  if (type == "2x")
    return OverSampleType::OVERSAMPLE_2X;
  if (type == "4x")
    return OverSampleType::OVERSAMPLE_4X;

  return OverSampleType::OVERSAMPLE_NONE;
}

std::string overSampleTypeToString(OverSampleType type) {
  switch (type) {
    case OverSampleType::OVERSAMPLE_2X:
      return "2x";
    case OverSampleType::OVERSAMPLE_4X:
      return "4x";
    default:
      return "none";
  }
}

OscillatorType oscillatorTypeFromString(const std::string &type) {
  if (type == "sine")
    return OscillatorType::SINE;
  if (type == "square")
    return OscillatorType::SQUARE;
  if (type == "sawtooth")
    return OscillatorType::SAWTOOTH;
  if (type == "triangle")
    return OscillatorType::TRIANGLE;
  if (type == "custom")
    return OscillatorType::CUSTOM;

  throw std::invalid_argument("Unknown oscillator type: " + type);
}

std::string oscillatorTypeToString(OscillatorType type) {
  switch (type) {
    case OscillatorType::SINE:
      return "sine";
    case OscillatorType::SQUARE:
      return "square";
    case OscillatorType::SAWTOOTH:
      return "sawtooth";
    case OscillatorType::TRIANGLE:
      return "triangle";
    case OscillatorType::CUSTOM:
      return "custom";
    default:
      throw std::invalid_argument("Unknown oscillator type");
  }
}

AudioEvent audioEventFromString(const std::string &event) {
  if (event == "playbackNotificationPlay")
    return AudioEvent::PLAYBACK_NOTIFICATION_PLAY;
  if (event == "playbackNotificationPause")
    return AudioEvent::PLAYBACK_NOTIFICATION_PAUSE;
  if (event == "playbackNotificationStop")
    return AudioEvent::PLAYBACK_NOTIFICATION_STOP;
  if (event == "playbackNotificationNextTrack")
    return AudioEvent::PLAYBACK_NOTIFICATION_NEXT_TRACK;
  if (event == "playbackNotificationPreviousTrack")
    return AudioEvent::PLAYBACK_NOTIFICATION_PREVIOUS_TRACK;
  if (event == "playbackNotificationSkipForward")
    return AudioEvent::PLAYBACK_NOTIFICATION_SKIP_FORWARD;
  if (event == "playbackNotificationSkipBackward")
    return AudioEvent::PLAYBACK_NOTIFICATION_SKIP_BACKWARD;
  if (event == "playbackNotificationSeekForward")
    return AudioEvent::PLAYBACK_NOTIFICATION_SEEK_FORWARD;
  if (event == "playbackNotificationSeekBackward")
    return AudioEvent::PLAYBACK_NOTIFICATION_SEEK_BACKWARD;
  if (event == "playbackNotificationSeekTo")
    return AudioEvent::PLAYBACK_NOTIFICATION_SEEK_TO;
  if (event == "playbackNotificationDismissed")
    return AudioEvent::PLAYBACK_NOTIFICATION_DISMISSED;
  if (event == "recordingNotificationResume")
    return AudioEvent::RECORDING_NOTIFICATION_RESUME;
  if (event == "recordingNotificationPause")
    return AudioEvent::RECORDING_NOTIFICATION_PAUSE;
  if (event == "routeChange")
    return AudioEvent::ROUTE_CHANGE;
  if (event == "interruption")
    return AudioEvent::INTERRUPTION;
  if (event == "volumeChange")
    return AudioEvent::VOLUME_CHANGE;
  if (event == "duck")
    return AudioEvent::DUCK;
  if (event == "ended")
    return AudioEvent::ENDED;
  if (event == "loopEnded")
    return AudioEvent::LOOP_ENDED;
  if (event == "audioReady")
    return AudioEvent::AUDIO_READY;
  if (event == "positionChanged")
    return AudioEvent::POSITION_CHANGED;
  if (event == "bufferEnded")
    return AudioEvent::BUFFER_ENDED;
  if (event == "recorderError")
    return AudioEvent::RECORDER_ERROR;
  if (event == "bufferingStateChanged")
    return AudioEvent::BUFFERING_STATE_CHANGE;
  if (event == "recordingNotificationStop")
    return AudioEvent::RECORDING_NOTIFICATION_STOP;
  if (event == "stateChange")
    return AudioEvent::STATE_CHANGE;
  if (event == "contextError")
    return AudioEvent::CONTEXT_ERROR;
  if (event == "recorderMaxDurationReached")
    return AudioEvent::RECORDER_MAX_DURATION_REACHED;

  throw std::invalid_argument("Unknown audio event: " + event);
}

std::string channelCountModeToString(ChannelCountMode mode) {
  switch (mode) {
    case ChannelCountMode::MAX:
      return "max";
    case ChannelCountMode::CLAMPED_MAX:
      return "clamped-max";
    case ChannelCountMode::EXPLICIT:
      return "explicit";
    default:
      throw std::invalid_argument("Unknown channel count mode");
  }
}

ChannelCountMode channelCountModeFromString(const std::string &mode) {
  if (mode == "max") {
    return ChannelCountMode::MAX;
  }
  if (mode == "clamped-max") {
    return ChannelCountMode::CLAMPED_MAX;
  }
  if (mode == "explicit") {
    return ChannelCountMode::EXPLICIT;
  }
  throw std::invalid_argument("Unknown channel count mode");
}

std::string channelInterpretationToString(ChannelInterpretation interpretation) {
  switch (interpretation) {
    case ChannelInterpretation::SPEAKERS:
      return "speakers";
    case ChannelInterpretation::DISCRETE:
      return "discrete";
    default:
      throw std::invalid_argument("Unknown channel interpretation");
  }
}

std::string panningModelToString(PanningModelType model) {
  switch (model) {
    case PanningModelType::EqualPower:
      return "equalpower";
    default:
      throw std::invalid_argument("Unknown panning model");
  }
}

PanningModelType panningModelFromString(const std::string &model) {
  if (model == "equalpower")
    return PanningModelType::EqualPower;

  throw std::invalid_argument("Invalid panning model: " + model);
}

std::string distanceModelToString(DistanceModelType model) {
  switch (model) {
    case DistanceModelType::Linear:
      return "linear";
    case DistanceModelType::Inverse:
      return "inverse";
    case DistanceModelType::Exponential:
      return "exponential";
    default:
      throw std::invalid_argument("Unknown distance model");
  }
}

DistanceModelType distanceModelFromString(const std::string &model) {
  if (model == "linear")
    return DistanceModelType::Linear;
  if (model == "inverse")
    return DistanceModelType::Inverse;
  if (model == "exponential")
    return DistanceModelType::Exponential;

  throw std::invalid_argument("Invalid distance model: " + model);
}

ChannelInterpretation channelInterpretationFromString(const std::string &interpretation) {
  if (interpretation == "speakers") {
    return ChannelInterpretation::SPEAKERS;
  }
  if (interpretation == "discrete") {
    return ChannelInterpretation::DISCRETE;
  }
  throw std::invalid_argument("Unknown channel interpretation");
}

std::string contextStateToString(ContextState state) {
  switch (state) {
    case ContextState::SUSPENDED:
      return "suspended";
    case ContextState::RUNNING:
      return "running";
    case ContextState::CLOSED:
      return "closed";
    default:
      throw std::invalid_argument("Unknown context state");
  }
}
} // namespace audioapi::js_enum_parser

// NOLINTEND(readability-braces-around-statements)
