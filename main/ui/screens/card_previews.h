// Previews and status lines for menu cards (ui/screens/card_window.h).
//
// Previews draw in the card's dial and read live data at draw time; the card
// repaints every second. Where a robot hasn't sent the data yet they draw a
// dim placeholder of the same shape.
#pragma once

#include "comms/link.h"
#include "ui/nav/navigator.h"
#include "ui/screens/card_window.h"

namespace ui::cards {

// ---- previews ----
// A dotted route to a goal (MISSION).
CardPreview route();
// Range cones from the last "rng" the robot sent (SENSORS), around `body`
// (a top-down image whose front-centre is at anchor_x, anchor_y; may be null).
CardPreview radar(comms::Robot& robot, const lv_image_dsc_t* body = nullptr, int anchor_x = 0, int anchor_y = 0);
// A ring of servos; the hottest one reported ("ht") is coloured by temperature.
CardPreview servo_ring(comms::Robot& robot, int count);
// A step response settling on its setpoint (PID).
CardPreview response();
// A speed gauge (MOTORS).
CardPreview gauge();

// ---- status lines ----
// Online and the robot's battery, or how long since it was heard.
CardStatusFn link_status(comms::Robot& robot);
// "6 missions • Wander": how many, and the one the chain opens on.
CardStatusFn missions_status(ChainPtr missions);
// The hottest servo, if reported; else "not ported yet".
CardStatusFn hottest_status(comms::Robot& robot);
CardStatusFn todo_status();

}  // namespace ui::cards
