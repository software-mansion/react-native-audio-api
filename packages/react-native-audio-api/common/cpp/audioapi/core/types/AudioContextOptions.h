#pragma once
#include <cstdint>

namespace audioapi {

enum class AndroidOutputProfile : std::uint8_t {
  Media,
  Game,
  VoiceCommunication,
};

} // namespace audioapi
