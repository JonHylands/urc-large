// The "calibrate" run screen: two pages in a chain.
//
//   Instructions   the robot's steps, numbered, and START (sends
//                  MISSION-STARTED, then moves on to the feedback page).
//   Feedback       a progress ring, the quality (0..3, as the BNO085 reports
//                  its accuracy), the robot's message, and CANCEL / SAVE.
//                  SAVE sends CALIBRATE-SAVE, and is enabled once the robot
//                  says it's ready; the robot answers "saved".
//
// The robot reports with {"type":"calib", p, q, msg, ready, saved}
// (comms/missions.h). Leaving the chain sends MISSION-ENDED, if started.
#pragma once

#include <string>

#include "board/board.h"
#include "comms/link.h"
#include "ui/nav/navigator.h"

namespace ui {

ChainPtr make_calibrate_run(board::Board& b, comms::Robot& robot, const std::string& category,
                            const comms::Mission& mission, lv_color_t accent);

}  // namespace ui
