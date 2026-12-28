#pragma once

#include <cmath>
#include <cstddef>
#include <limits>

// https://webaudio.github.io/web-audio-api/

namespace audioapi {

inline constexpr size_t MAX_FFT_SIZE = 32768;
inline constexpr int CENTS_PER_OCTAVE = 1200;
inline constexpr int SEMITONES_PER_OCTAVE = 12;
inline constexpr int BIQUAD_GAIN_DB_FACTOR = 40;
inline constexpr float CENTS_TO_OCTAVES = 1.0f / CENTS_PER_OCTAVE;

inline constexpr float MOST_POSITIVE_SINGLE_FLOAT =
    static_cast<float>(std::numeric_limits<float>::max());
inline constexpr float MOST_NEGATIVE_SINGLE_FLOAT =
    static_cast<float>(std::numeric_limits<float>::lowest());
inline const float LOG2_MOST_POSITIVE_SINGLE_FLOAT = std::log2(MOST_POSITIVE_SINGLE_FLOAT);
inline const float LOG10_MOST_POSITIVE_SINGLE_FLOAT = std::log10(MOST_POSITIVE_SINGLE_FLOAT);

} // namespace audioapi
