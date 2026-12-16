# Where we left off (2026-12-16, late evening)

Handoff notes for the next session. Delete or update as things get done.

## State

- **Committed and pushed:** everything here. `1670f08` has the Roz run screens; the commit after
  it has the Roz SENSORS screen and everything that came with it:
  - `main/ui/screens/roz_sensors.*`: six pages (ranges, range history, IMU, flow, power and
    button, servos) sharing one `SensorSession`.
  - `main/ui/screens/roz_draw.h`: drawing helpers shared with `roz_run.cpp`, moved out of it.
  - `main/ui/images/roz_pose_*`: the posed Roz's body core and head images, made by
    `tools/make_roz_topdown.py`. `roz_topdown.c` was regenerated too; it changed slightly
    because the neck is now drawn in a different order.
  - `components/comms`: the packet list is in `link.h`; `Link::inject` was added for testing.
  - Dev console: `rx ROBOT JSON` injects a packet as if the robot had sent it, and logging is
    muted during `snap`. `tools/urc_console.py` has `rx` to match.
  - `tools/robot_sim.py`: its Roz serves the SENSORS screen, lying in `LYING_POSE` while someone
    gently moves it by hand.
  - README: a section on the dev console and the Roz screens.
- The matching Roz changes are committed and pushed too (Roz `7161b4c`): see "Where we left off (2026-12-16)" in
  `../Roz/ROZ_WORKLIST.md`.
- The firmware on the board is the latest build.

## Menu cards and the backdrop (2026-12-16, on the desktop)

- Menus are chains of cards (`main/ui/screens/card_window.*`, previews and status lines in
  `card_previews.*`), replacing ChooseWindow. Jon picked this from the mockups on the design canvas
  https://claude.ai/artifact/XfXRk9tUzgN9QJRUxYfTGZ (options A chain, B dial, C list). The menu entry
  is now MISSIONS (plural: it chooses).
- Mission cards have a round RUN button and a link status line.
- `main/ui/backdrop.*`: a dithered vertical gradient, one per accent colour, on every "choose this"
  window (menu cards, mission cards, admin, themes). It follows the theme's background and is
  re-rendered on a theme change (`Navigator::rebuild_all` calls `backdrop::clear`). Its strength is
  `kStrength` (2 = twice the canvas design, as Jon asked after seeing it on the board).
- Generic drawing helpers moved from `roz_draw.h` to `main/ui/draw.h`.
- Still open:
  - The leaf windows (run, sensors, diagnostics) are still flat black. Jon wants to try the
    gradient on them.
  - The instrument colours now come from the theme. These are new, optional theme keys: `text`, `dim`,
    `panel`, `panel_edge`, `ring`, `tick`, `tick_minor` and `grid`. A theme that leaves them out
    gets a dark or a light set to match its background. `draw::kText` etc. are references
    into the live palette. On the board, Modern Light is now readable everywhere.
  - Modern Light needs better colours (Jon: "that can wait"). What stood out: the theme's yellow
    `warning_label` ("waiting for Roz...", "swipe up and hold to end") is hard to read on white, the
    run screen's map readouts are very pale, and the doubled gradient makes the bottom fairly grey.
  - Jon will photograph each robot in a light box, so the robot pages can be cut-outs on the
    themed backdrop instead of photos of rooms. Plan: a tools/ script that removes the light-box
    background and writes 480x480 images with alpha (about 690 KB each in PSRAM).
  - The Crawler's orange tint looks olive at double strength. Maybe tint warm accents less.
- Desktop builds: ESP-IDF v5.5.7 at `~/esp/esp-idf`, `idf.py -B build-desktop`. The URC is on
  `/dev/ttyACM1` there, the GEEK on ACM0 (`tools/urc_console.py` defaults to ACM0).

## The SENSORS protocol (Roz, between missions)

    URC -> Roz   {"type":"SENSORS-START"} / {"type":"SENSORS-STOP"}
                 {"type":"TORQUE","on":bool}    all 16 servos
    Roz -> URC   {"type":"sensors", rng[5], raw[5], imu[pitch,roll,yaw], flow[dx,dy], rv, ps, btn,
                  pose[LF,RF,LR,RR coxa, head yaw, tail base, tail end]}   10 Hz, about 180 bytes
                 {"type":"servos", t[16] C, v[16] volts x10, q[16] 0/1}    2 Hz, about 180 bytes

The URC re-sends START every 2 s while no sensors packet arrives. Opening the screen turns the
screensaver off. Roz sends sensors and servos packets on separate passes of its loop: a burst of
both overflowed the GEEK's USB input buffer. Roz's own bridge (`../urc/urc_peer`, 1000-byte UART
buffer) should be fine.

## To check on the real robot

1. **Leg drawing on the servos page.** Each foot is drawn at a fixed reach (107.7 mm, the
   standing reach), as Roz's log viewer does. Lying down, the femur and tibia fold, and the real
   reach is about 87 mm, so the lying feet are drawn about 20 mm too far out. Jon wasn't sure the
   leg positions looked right. Compare with the real robot, then decide whether to add the eight
   femur and tibia positions to `pose` (it would still fit: about 215 bytes).
2. **Head and tail signs.** Turn the head and bend the tail by hand with torque off, and check the
   drawing turns the same way. The signs come from the viewer, which marks them as guesses
   (Roz worklist task 8 has the same open question).
3. **Flow axes.** The flow page draws sensor x to the right and y up. That's a guess; push Roz
   forward and see which way the trace goes.
4. **Torque on.** It sets each servo's goal to its present position before enabling torque, so
   nothing should jump. Check that it holds still.
5. **IMU units.** pitch, roll and yaw are shown as degrees, as they come from the head board.
6. CALIBRATE on the IMU page is disabled until the BNO085 head is fitted. Then: turn calibration
   on, move Roz around while the URC shows the reported accuracy, then save. Roz will need to
   send that accuracy.

## Testing without the robot

- Desktop simulator: copy `tools/robot_sim.py` to the desktop, then run
  `python3 -u robot_sim.py roz --quiet` with the GEEK plugged in.
  The GEEK's bridge seems to stall (and stop acking the URC) when nothing reads its USB serial,
  so start the simulator before testing.
- No GEEK: inject packets from this machine with the dev console, e.g.
  `python3 tools/urc_console.py rx ROZ '{"type":"sensors","pose":[773,225,299,782,511,511,511]}'`.
  The scratchpad script used for this today was `sens_test.py`, which fed fake sensors at
  10 Hz in a thread while taking snaps. Recreate it if needed: it was about 60 lines.

## Small loose ends

- One GEEK `send failed ESP_ERR_ESPNOW_ARG` was still seen after the burst fix; it's rare and
  harmless, cause unknown.
- "waiting for Roz..." sits under the title (y 62) and overlaps the IMU page's yaw readout and
  the servos page's head label until data arrives.
- Roz's SERVOS card is still a placeholder (todo): it shows the hottest servo if one is reported.
