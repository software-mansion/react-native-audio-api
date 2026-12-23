#pragma once

#include <array>

namespace audioapi::encoding::vorbis_order {

/// Vorbis I §4.3.9 defines speaker positions for 1 to 8 channels; Opus channel mapping family 1
/// reuses them (RFC 7845 §5.1.1.2).
inline constexpr int MAX_CHANNELS = 8;

/// For each channel in Vorbis order, the input channel that feeds it. Encoder input above 2
/// channels is in WAVE order, the one the iOS and Android writers use: L R C LFE, then the
/// surrounds, which for 4 and 6 channels is the Web Audio quad and 5.1 order. Indexed by channel
/// count - 1.
inline constexpr std::array<std::array<int, MAX_CHANNELS>, MAX_CHANNELS> kSourceChannel = {{
    {0},                      // mono
    {0, 1},                   // L R
    {0, 2, 1},                // L C R            <- L R C
    {0, 1, 2, 3},             // L R Ls Rs
    {0, 2, 1, 3, 4},          // L C R Ls Rs      <- L R C Ls Rs
    {0, 2, 1, 4, 5, 3},       // L C R Ls Rs LFE  <- L R C LFE Ls Rs
    {0, 2, 1, 5, 6, 4, 3},    // L C R Ls Rs Cs LFE <- L R C LFE Cs Ls Rs
    {0, 2, 1, 6, 7, 4, 5, 3}, // L C R Ls Rs Rls Rrs LFE <- L R C LFE Rls Rrs Ls Rs
}};

} // namespace audioapi::encoding::vorbis_order
