// Copy to secrets.h (gitignored) and fill in each robot's WiFi STA MAC: the
// MAC of the ESP32 on the robot that runs urc_peer, or of the GEEK bridge
// (peer/geek_bridge.py) when testing with tools/robot_sim.py.
// Leave a robot all zeros if it isn't set up yet.
#pragma once

#include <cstdint>

namespace secrets {

inline constexpr uint8_t CRAWLER_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
inline constexpr uint8_t PENDU_MAC[6]   = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
inline constexpr uint8_t ROZ_MAC[6]     = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

}  // namespace secrets
