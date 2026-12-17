// The run screens a mission can name (its "screen"): a fixed set, here on
// the URC. A robot names one per mission; one the URC doesn't know falls
// back to the generic screen, with a hint.
//
//   telemetry   the generic run window (RunWindow): status, nav, pause/resume
//   roz-nav     Roz's radar / map / body chain (ui/screens/roz_run.h)
//   calibrate   instructions, then feedback (ui/screens/calibrate_run.h)
//   sample      the generic window, sending nothing (the offline Sample mission)
#pragma once

#include <string>

#include "board/board.h"
#include "comms/link.h"
#include "lvgl.h"

namespace ui {

// RUN on `mission`: push its run screen. `default_screen` is used when the
// mission names none.
void run_mission(board::Board& b, comms::Robot& robot, const std::string& category, const comms::Mission& mission,
                 lv_color_t accent, const std::string& default_screen);

}  // namespace ui
