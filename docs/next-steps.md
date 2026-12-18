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

## Planned: hold-to-run trigger, run marks and a clapperboard (designed 2026-12-18)

Agreed with Jon; nothing built yet. It's part of a wider plan for tracking test runs and their
videos: the full design is in `../crawler/NOTES.md` ("Run tracking, video and the URC trigger").
**For Crawler only for now.** Crawler's missions use the generic run screen (`RunWindow`,
`run_screens.*`, screen "telemetry"), which Pendu's use too: build it there, switched on per robot
(set up in `main/robots.cpp`, Crawler only). Leave Roz's run screen (`roz_run.*`) as it is: Roz
gets it when it moves to the shared controller. The URC's part:

- **The trigger:** a single hold button on a cable plugged into the URC that's in control, plus a
  second line that tells the URC a trigger is plugged in. As on the old MicroPython URC
  (`../urc/code/rover_window.py`), both are inputs with pull-ups, **active low**: the detect line
  reads low when the trigger is plugged in, the button line low while held. A cut wire on either
  reads unplugged or released, so it pauses. The old URC used GPIO15 (button) and GPIO16
  (detect), but on URC-LARGE GPIO16 is the touch controller's INT: choose free pins, and add
  them to `docs/hardware.md`.
- **Prior art:** the old URC already does hold-to-run (`MissionRun` in
  `../urc/code/robot_session.py`, statuses N/C, RELEASE, OFF, ON). Port its logic, including
  two rules:
  - The trigger must be released once after the mission opens before it can start the robot,
    so a trigger already held (or taped down) can't set it off.
  - Paused is repeated every second (always safe); running is never repeated, so after a lost
    link the robot stays stopped until the trigger is pressed again.
- **The plug sets the mode,** at mission start: trigger plugged in means **hold-to-run**, for
  RoboMagellan competitions that require it; no trigger means **touch** mode, tap to pause, as
  today, for casual testing. No press-to-stop mode is planned.
- **Hold-to-run:**
  - The mission starts paused, as now; holding the trigger sends go, and releasing it sends
    pause at once. Pressing again resumes. The URC never sends go without the button held.
  - The mode is fixed for the run. Unplugging mid-run counts as a release (pause), and the URC
    must not drop into touch mode. It says the trigger was unplugged; plug it back in and hold,
    or end the run.
  - Any fault reads as "not held": the button is normally open, so a cut wire reads released, and
    a failing detect line reads unplugged, which also pauses.
  - The URC sends HELLO more often, and asks the robot for a short link timeout (about 1 s
    instead of 6) for the run.
  - The run screen shows the mode large, so competition mode can't be mistaken for casual.
- **Touch mode:** pause on touch-down anywhere on the run screen's large area, at once, however
  long the press: a panicked press is often held. Today `RunSession::toggle_pause`
  (`main/ui/screens/roz_run.cpp`) toggles on a tap; check when it fires.
- **Marks:** a separate mark button in a corner of the run screen, in both modes (the trigger has
  only one button). A tap drops a "look here" event into the robot's log. Never on the pause area.
- **Clapperboard:** at mission start, the run screen shows a QR code with the run ID and the
  robot's clock for a few seconds, to hold up to a camera. It syncs video to the log exactly.
- **Protocol:** new messages or fields are needed (a mark, the mode at mission start, the link
  timeout request, the run ID for the QR code). Change `protocol/urc_protocol.schema.json` first,
  then copy it to Roz and Crawler as usual.
- **The web URC** has no trigger: touch mode and marks only.
- **Robot side** (Crawler only for now; Roz gets it when it moves to the shared controller): log the mode in the run's header, log trigger
  releases and marks as events, and honour the shorter link timeout. Check that Crawler's STM32
  acts on a pause straight from the bridge, so a stuck Pi can't delay a stop.

## Menu cards and the backdrop (2026-12-16, on the desktop)

- Menus are chains of cards (`main/ui/screens/card_window.*`, previews and status lines in
  `card_previews.*`), replacing ChooseWindow. Jon picked this from the mockups on the design canvas
  https://claude.ai/artifact/XfXRk9tUzgN9QJRUxYfTGZ (options A chain, B dial, C list). The menu entry
  is now MISSIONS (plural: it chooses).
- Mission cards have a round RUN button and a link status line. Missions come from the robot
  (see "Missions from the robot" below).
- `main/ui/backdrop.*`: a dithered vertical gradient, one per accent colour, on every "choose this"
  window (menu cards, mission cards, admin, themes). It follows the theme's background and is
  re-rendered on a theme change (`Navigator::rebuild_all` calls `backdrop::clear`). Its strength is
  `kStrength` (2 = twice the canvas design, as Jon asked after seeing it on the board).
- Generic drawing helpers moved from `roz_draw.h` to `main/ui/draw.h`.
- Still open:
  - The leaf windows (run, sensors, diagnostics) have the gradient too now.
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

## Rendering performance (2026-12-16, desktop)

The radar run page took ~124 ms to render each 200 ms refresh (63% of the LVGL core). It now takes
about 24 ms while only the ranges change, 53 ms while turning and 74 ms for both; idle frames are a
few ms. What mattered, measured on the board:

- Build: `-O2` instead of `-Og`, a 32 KB instruction cache (code runs from PSRAM), and an LVGL
  circle-mask cache of 16 rather than 4. Together about 35% off every frame. They are in
  `sdkconfig.defaults`; the untracked `sdkconfig` was edited to match (or delete it and rebuild).
- Invalidate only what changed: `draw::set_text` and the `set_*_color` setters leave an object alone
  if the value is the same (LVGL redraws it otherwise), and `draw::invalidate_ring` marks just an
  annulus. LVGL keeps only 32 dirty areas (`LV_INV_BUF_SIZE`, hard-coded); past that it redraws the
  whole screen.
- LVGL redraws each dirty area separately and runs every draw callback for each. A draw task that
  misses the area still costs a malloc and a dispatch, so `draw::Painter` now skips anything
  outside the layer's clip area.
- Arcs are expensive (masks per pixel). Static ones are better baked: `backdrop::bake` renders the
  gradient plus a page's static shapes (the radar's ring band and cone backgrounds) into one
  full-screen image, and `ui/sprites.*` pre-renders the navigator's edge arcs (14 ms a frame as
  lv_arc widgets). `Painter::ring` draws full rings as a circle border, half the cost of arcs.
- Backdrop: the strip is 96 px wide (LVGL draws each tile separately: 32 px cost 36 ms a full
  screen, 96 px 27 ms) and the screen no longer fills its colour under it (14 ms).
- Per full screen, for reference: flat fill 14 ms, RGB565 image 22 ms, tiled 96 px strip 27 ms.
- The map and body run pages and all six SENSORS pages now redraw only when what they show
  changes, and only their drawing's region (`SensorPage::changed`, `draw::invalidate_rect`);
  static parts are baked. The map draws from the view it invalidated for, not live telemetry
  (a packet can land between the two). Idle, they all draw nothing.
- Lines cost ~70 us each whatever their length, so traces go through `Painter::polyline`, which
  simplifies them first (0.5 px). The map simplifies its trail in fixed blocks so old segments
  never move. History went from 56 to 37 ms a reading, Flow from 43 to 29.
- `Painter::dashed_line`: LVGL dashes only horizontal and vertical lines, so the map's line to
  the target used to draw solid.
- Menu cards: the dial is its own canvas, redrawn only when a live preview's data changes
  (`CardPreview::version`, the robot's packet count); idle cards draw nothing (they redrew the
  whole screen every second, 62 ms). `ui/sprites.h` caches pre-rendered images (the tick ring,
  the preview's scaled Roz), dropped on a theme change. The pressed dial's rim never showed (an
  arc from 0 to 360 is empty); it does now.
- Swipe frames are ~50 ms (were ~80): the floor is PSRAM bandwidth (the backdrop alone is ~27 ms
  a full screen). Faster PSRAM (120 MHz, experimental on the S3) is the remaining lever; not tried.
- Still heavy, if it matters: the IMU page while yaw turns (~74 ms; ticks, marks and attitude
  disc), Servos while the pose changes (~46 ms), and the radar while turning (~53 ms).

## Missions from the robot (2026-12-16)

The robot owns what it can do, and the URC owns how it's shown. The protocol is in
`components/comms/include/comms/missions.h`:
- **Stage 1.** Opening a robot's menu sends `MISSION-CATEGORIES`. The robot answers with its
  categories: name, accent, count and description. The MISSIONS card shows "loading",
  "N categories", "offline • sample only" (no answer in 2 s), or "robot didn't send missions"
  (heard from, but no answer). While the card shows, the URC asks again every 10 s.
- **Stage 2.** Opening a category sends `MISSION-LIST`. The answer holds every mission: name,
  `screen`, description and calibration `steps`. Lists are asked for again on each visit to
  the robot's menu. The chains are kept while their contents are unchanged, so they reopen
  where you left them.
- **Run screens** (`main/ui/screens/run_screens.h`): `telemetry`, `roz-nav`, `calibrate`
  and `sample`. A robot may name a screen this URC doesn't have; it gets the generic one, with
  a hint. Each robot has a default screen for missions that name none (Roz: `roz-nav`).
- **Calibration** (`calibrate_run.h`): steps, then START, then a progress ring, quality and
  message, with SAVE once the robot says it's `ready`. Leaving the screen sends `MISSION-ENDED`.
- **Descriptions:** a dim "i" marks a tappable title. The overlay blocks edge swipes until
  it's closed (`Navigator::set_modal`).
- `MISSION-STARTED` now also carries `cat`.
- **Tested:** all of this end to end with `tools/robot_sim.py roz` through the GEEK. The
  simulator mirrors Roz's Normal and Tests, and adds a made-up Calibration category (a fake
  12 s IMU calibration, and a mission with an unknown screen).
- **Still to do:**
  - Pendu and the Crawler: their code doesn't answer yet, so they show Sample only. Not
    planned (Jon, 2026-12-17): only Roz is worked on; the other robots are in pieces, on the
    shelf or not done.
  - Roz: done in `../Roz/python/roz` (navigators.py `MISSION_CATEGORIES`; commit fdfb73c).
    Its categories are Normal (Wander, Quick Trip) and Tests (Simple, Straight, Sidestep,
    Lidar Scan). It needs testing on the robot, with its bridge updated first. Calibration
    waits for the BNO085 head: `RozIMUCalibrationNavigator` exists but isn't offered yet,
    and would need to send `calib` packets.

## Long packets (2026-12-16)

Packets over ESP-NOW's 250 bytes, up to about 3.9 KB, are split into fragments
(`~IINC:` + chunk) and joined again at the other end. Small packets are unchanged.
- **The URC:** `components/comms/include/comms/fragment.h`, used by `Link`. It has a
  desktop test in `components/comms/test/`.
- **Elsewhere:** `peer/frag.py`, used by the robots' bridge (`peer/urc_peer`) and
  `tools/robot_sim.py`. The GEEK bridge passes fragments through untouched; it answers
  `K` after each `S` line, for flow control.
- **Testing:** the dev console's `rx` splits long packets as a robot would, `rxskip N`
  loses fragment N, and `tx ROBOT JSON` sends one.
- **Tested:** long packets got through both ways on the GEEK, and the new urc_peer code
  worked on the GEEK's MicroPython.
- **To do on Roz:** copy the new bridge to its ESP32 (`peer/urc_peer/README.md`).

## The SENSORS protocol (Roz, between missions)

    URC -> Roz   {"type":"SENSORS-START"} / {"type":"SENSORS-STOP"}
                 {"type":"SENSORS-START","servos_ms":200}   the SERVOS screen: servo packets at 5 Hz
                 {"type":"TORQUE","on":bool}    all 16 servos
                 {"type":"TORQUE","id":3,"on":bool}   one servo; on holds it where it is
    Roz -> URC   {"type":"sensors", rng[5], raw[5], imu[pitch,roll,yaw], flow[dx,dy], rv, ps, btn,
                  pose[LF,RF,LR,RR coxa, head yaw, tail base, tail end]}   10 Hz, about 180 bytes
                 {"type":"servos", t[16] C, v[16] volts x10, q[16] 0/1, p[16] position (-1: no answer),
                  l[16] load %}    2 Hz (servos_ms if asked), about 300 bytes: two fragments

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
2. **Head and tail signs.** Now known (Roz, 2026-12-16/17): a higher Head Yaw turns the head
   left, and a higher Tail Base or Tail End swings the tail right (the two servos are mounted the
   same way), and a higher Head Pitch tips the nose down. Check that the drawings turn the same
   way, with torque off and the head and tail moved by hand.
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
- "waiting for Roz..." goes where each page has room (`waiting_y()` / `waitingY()`): under the
  title, but under the yaw readout on IMU and above the legend on Servos (fixed 2026-12-17).
- Baked backgrounds (450 KB of PSRAM each) used to be kept for every SENSORS page, 2.25 MB
  with SENSORS open. Now a screen's is rendered as it starts loading (22-25 ms on the URC) and
  freed once it has slid out, so at most two exist, mid-swipe (fixed 2026-12-17). The dev
  console's `snap` also streams the frame in pieces now instead of copying all 460 KB, and `mem`
  (`urc_console.py mem`) prints free PSRAM and internal RAM.
- Roz's SERVOS screen (redesigned 2026-12-17 from the canvas mockups, Jon's choice: no grid).
  It opens on Roz from above, posed from the coxas, head yaw and tail; each part has a soft outline
  in its hottest servo's colour, with a label in a fixed place round the drawing. Tap a part
  to open its page; the six part pages are one chain:
  - a leg from outside, posed from its femur and tibia (the IK in reverse), with a small "coxa from
    above" inset and a cell per servo;
  - the head (yaw from above, pitch from the right) and the tail (from above);
  - RELAX LEG / HEAD / TAIL switches just that part (one TORQUE per servo). Jon: "perfect".
  Tap a servo for its page (dial, temp, volts, load, torque); swiping there stays within the part.
  Geometry and signs are shared in `main/ui/screens/roz_body.h` and `web/js/screens/roz_body.js`.
  Checked on the URC with injected packets and on the web URC with the simulator; not yet with
  real servos. `tools/robot_sim.py` now has per-servo torque, honours `servos_ms`, and sends
  positions and loads, moving one relaxed part at a time by hand.
- **The protocol is defined once** (2026-12-17, Roz work list task 18): see the README's
  Protocol section and `docs/protocol.md`. `protocol/test_urc_protocol.py` checks the
  examples, that the docs are current, that every type the C++ and JS send or handle is in the
  schema, that the simulator's packets match, and that Roz's copy is identical. On the way it
  found that the simulator crashed on CALIBRATE-SAVE with no calibration running, and ignored
  SHUTDOWN (both fixed). `obstacle` (a string from Roz, a number from the Crawler) is now kept
  as text, and the generic run screen shows either.
- **One URC controls Roz** (Jon, 2026-12-17). The first URC heard has control and keeps it
  between missions. Another asks (TAKE CONTROL) and the controller gets ALLOW / NO; a
  controller silent for 10 s loses it to the next URC heard. A handover during a mission ends
  the mission. Roz's menu cards are gated (`ui/control_overlay.*`, `web/js/screens/control.js`),
  and SENSORS / SERVOS / POWER go back to the menu, saying why, if control goes elsewhere or a
  mission is running. The rules live in Roz's `python/roz/control.py`. The bridge tags packets
  with the sender's MAC and addresses replies (`peer/urc_peer`), and `web/urc_web.py` does the
  same per page. Tested on the URC with injected packets and on the web URC against the sim
  (`tools/robot_sim.py` has the same rules), with curl as the second URC. **Roz's bridge still
  runs the old files: install peer/urc_peer on it before trying this on the robot.**
- Directions (Jon, 2026-12-17): an AX-12 seen from the horn side turns clockwise as its position
  rises. On Roz, a higher Head Pitch tips the nose down.
