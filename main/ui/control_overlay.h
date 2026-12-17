// Which URC controls a robot (comms::Robot::control, Roz's control.py): the
// URC side of handing control over (Jon, 2026-12-17).
//
// Only the URC in control can use Roz's menu (missions, SENSORS, SERVOS,
// POWER). Another URC sees who has control and can ask for it; the
// controller is asked ALLOW / NO over whatever it's showing. The screens
// for between missions also close if a mission is running.
#pragma once

#include <cstddef>
#include <functional>

#include "comms/link.h"
#include "lvgl.h"

namespace ui {

// Wrap a robot's menu action: it runs only if this URC may use the robot now
// (it has control, or the robot doesn't say, and no mission is running).
// Otherwise a panel says why, with TAKE CONTROL to ask for it; the action
// runs once control comes.
std::function<void()> control_gate(comms::Robot& robot, lv_color_t accent, std::function<void()> action);

// Ask ALLOW / NO, over any screen, when another URC asks for control of
// `robot`. Once per robot, at startup. No answer in 30 s is a no.
void watch_control_requests(comms::Robot& robot, lv_color_t accent);

// For a screen meant for between missions, opened at navigation depth
// `depth`: if this URC has lost control or a mission is running, go back to
// that depth (the robot's menu) and say why. Returns true if leaving.
bool leave_if_not_ours(comms::Robot& robot, size_t depth, lv_color_t accent);

}  // namespace ui
