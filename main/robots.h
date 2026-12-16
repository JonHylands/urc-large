// The robots URC-LARGE knows about: their photos, comms links, menus and
// missions (from the MicroPython URC's rover/balance/roz/ttrobot windows).
#pragma once

#include "board/board.h"
#include "ui/nav/navigator.h"

namespace robots {

// Register each robot with comms::Link and build the robot chain.
ui::ChainPtr build_chain(board::Board& b);

}  // namespace robots
