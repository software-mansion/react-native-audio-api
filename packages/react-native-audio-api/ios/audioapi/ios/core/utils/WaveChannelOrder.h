#pragma once

#include <AudioToolbox/AudioToolbox.h>

/// The WAVE channel order in Core Audio terms: L R C LFE, then the surrounds, the order of the
/// WAVE_FORMAT_EXTENSIBLE mask bits. Encoders take multichannel input in it (the Android WAV
/// writer and the Opus encoder too) and decoders give it back, so the two must agree: every
/// waveLayoutTag() sorts to itself under waveOrderRank().
namespace audioapi::ios {

/// The layout of WAVE-ordered audio with @p channelCount channels. For 4 and 6 channels it is the
/// Web Audio quad and 5.1 order. 0 for mono and stereo, which need no layout.
inline AudioChannelLayoutTag waveLayoutTag(int channelCount) {
  switch (channelCount) {
    case 3:
      return kAudioChannelLayoutTag_WAVE_3_0;
    case 4:
      return kAudioChannelLayoutTag_Quadraphonic;
    case 5:
      return kAudioChannelLayoutTag_WAVE_5_0_A;
    case 6:
      return kAudioChannelLayoutTag_WAVE_5_1_A;
    case 7:
      return kAudioChannelLayoutTag_WAVE_6_1;
    case 8:
      return kAudioChannelLayoutTag_WAVE_7_1;
    default:
      return 0;
  }
}

/// Position of a speaker in WAVE order: the bit of its WAVE_FORMAT_EXTENSIBLE channel mask, which
/// is also the order Android and FFmpeg decode to. Core Audio's label numbers follow it only up to
/// LFE: they put the side pair (Ls Rs) before the rear pair (Rls Rrs) and the back center (Cs),
/// and its own bitmap API maps the mask bits otherwise than its WAV writer, so no Core Audio
/// query gives this order. Speakers WAVE has no bit for go after the rest, in label order.
inline int waveOrderRank(AudioChannelLabel label) {
  switch (label) {
    case kAudioChannelLabel_Left:
      return 0;
    case kAudioChannelLabel_Right:
      return 1;
    case kAudioChannelLabel_Center:
      return 2;
    case kAudioChannelLabel_LFEScreen:
      return 3;
    case kAudioChannelLabel_RearSurroundLeft:
      return 4;
    case kAudioChannelLabel_RearSurroundRight:
      return 5;
    case kAudioChannelLabel_LeftCenter:
      return 6;
    case kAudioChannelLabel_RightCenter:
      return 7;
    case kAudioChannelLabel_CenterSurround:
      return 8;
    case kAudioChannelLabel_LeftSurround:
    case kAudioChannelLabel_LeftSurroundDirect:
      return 9;
    case kAudioChannelLabel_RightSurround:
    case kAudioChannelLabel_RightSurroundDirect:
      return 10;
    case kAudioChannelLabel_TopCenterSurround:
      return 11;
    case kAudioChannelLabel_VerticalHeightLeft:
      return 12;
    case kAudioChannelLabel_VerticalHeightCenter:
      return 13;
    case kAudioChannelLabel_VerticalHeightRight:
      return 14;
    case kAudioChannelLabel_TopBackLeft:
      return 15;
    case kAudioChannelLabel_TopBackCenter:
      return 16;
    case kAudioChannelLabel_TopBackRight:
      return 17;
    default:
      return 18 + static_cast<int>(label);
  }
}

} // namespace audioapi::ios
