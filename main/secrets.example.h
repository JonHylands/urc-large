// Copy to secrets.h (gitignored) and fill in. Not used by the bring-up build yet.
#pragma once

#include <cstdint>

namespace secrets {

inline constexpr uint8_t ROVER_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
inline constexpr uint8_t ROZ_MAC[6]   = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
inline constexpr uint8_t PENDU_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

}  // namespace secrets
