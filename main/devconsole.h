// Development console on the USB serial port (tools/urc_console.py drives it):
//
//   snap                              dump the screen (base64 RGB565)
//   tap X Y                           a short press
//   swipe X0 Y0 X1 Y1 MS              press, move over MS, release
//   hold X0 Y0 X1 Y1 MS HOLD_MS       the same, holding HOLD_MS before release
//   rx ROBOT JSON                     handle JSON as a packet from ROBOT
//
// Touches are injected in place of the touch chip's, so they go through the
// navigator's edge swipes like real ones.
#pragma once

namespace devconsole {

void start();

}  // namespace devconsole
