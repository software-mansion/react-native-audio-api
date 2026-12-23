#pragma once

#include <numbers>

namespace audioapi {

// https://webaudio.github.io/web-audio-api/
inline constexpr int RENDER_QUANTUM_SIZE = 128;
inline constexpr int MAX_CHANNEL_COUNT = 32;
inline constexpr int DEFAULT_CHANNEL_COUNT = 2;
inline constexpr float DEFAULT_SAMPLE_RATE = 44100.0f;
inline constexpr float MAX_SAMPLE_RATE = 768000.0f;

inline constexpr float PI = std::numbers::pi_v<float>;

} // namespace audioapi
