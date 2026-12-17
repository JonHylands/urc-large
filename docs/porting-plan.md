# Porting plan: MicroPython URC → URC-LARGE (C++ / LVGL 9)

The source is `~/Dropbox/development/urc/code` (MicroPython on a GC9A01 240×240 panel with CST816 touch).

## What the old URC does (summary)

### Navigation

- `WindowManager` holds a **stack of window chains**:
  - Swipe left or right at the screen edges to cycle through the windows in a chain.
  - Swipe up from the bottom to pop a level ("back").
- The top level is the **Admin chain** [Admin, Theme]:
  - Admin shows "UNIVERSAL ROBOT CONFIGURER" and the battery voltage.
  - Tapping the title pushes the **robot chain** [Rover "CRAWLER", Balance "PENDU", Roz, TTRobot].
- Each robot page is a full-screen picture. Tapping it opens a **Choose** menu with entries such as
  MISSION / SENSORS / MOTORS / PID / SERVOS.

### Screens that matter

- **Mission run screens** (Rover, Roz, Pendu). They show:
  - status (PAUSED/RUNNING/N-C) and an mm:ss timer
  - NAV, the FSM state and the target name
  - range and bearing to target, position and heading
  - robot volts and URC volts
  - Rover only: GPS sats and fix
- Roz and Pendu send `MISSION-STARTED` when a run starts, `MISSION-STATUS` when you tap to pause, and
  `MISSION-ENDED` on exit.
- The Rover run screen only listens, and pauses via physical trigger pins (15/16). **Not being ported:** URC-LARGE
  has no deadman trigger switch (for now), so the Rover run screen will pause from the touchscreen instead.
- **Pendu PID tuning:**
  - `GET_PID` is sent on entry; the robot replies with `pid_p`/`pid_i`/`pid_d`.
  - Each term is edited on a numeric keypad, and `SET_PID` is sent on OK.
- **Rover cone map:** reads `gps-01.json`, projects lat/lon to local metres, and draws the cones on a grid.
- **Numeric keypad window:** 3×4 keys, sign toggle, OK and X.
- **Theme picker:** modern_dark or modern_light.

### Comms

- **ESP-NOW, one JSON object per packet, no type field from the robot.**
  - Robot → URC keys: `rv`, `heading`, `pos[x,y]`, `t_pos[x,y]`, `t_name`, `nav`, `obstacle`,
    `gps_sc`, `gps_sf`, `state`, `pid_*`.
  - There is no channel setting, encryption, acknowledgement, sequence number or sender filtering.
- `urc_peer` (on the robot side) bridges ESP-NOW and UART at 1 Mbaud, newline-delimited JSON.

### Stubs and half-done work in the old code

- Real sleep is stubbed.
- Many SENSORS, MOTORS and CONFIGURE entries only print.
- SET MODE (RC or AUTO) is chosen but never sent.
- The cone-set include/exclude editor is not wired up.
- There's a prototype circular rotary picker.
- There's a Google-Maps waypoint page, and microdot is vendored but never used.

## Proposed structure

```
components/board/   BSP — done (bring-up)
components/comms/   EspNowLink: peers from data/robots.json, JSON (cJSON) encode/decode,
                    RX queue → LVGL task, link-quality / last-seen per robot
main/ui/            Theme, Nav (chain stack), widgets, screens
main/robots/        One module per robot: menu entries + mission defs + telemetry model
```

## Mapping old to new

| Old | New |
|---|---|
| `WindowChain`, edge sliders | An LVGL `tileview` per chain (horizontal swipe), or a custom `Nav` over screens with `LV_EVENT_GESTURE` |
| Bottom slider = back | Swipe-down or swipe-up gesture, plus an explicit back button for round-edge reachability |
| Touch FSM (press/drag/double/long) | Built into LVGL indev: `CLICKED`, `LONG_PRESSED`, `GESTURE`, scroll |
| JPG robot images | 480×480 (or smaller) RGB565 C arrays, or files on LittleFS through LVGL's FS and decoder |
| NotoSans 15/20/25/32 bitmap | NotoSans converted with `lv_font_conv` at ~2× sizes |
| `Color.*` static theme | `ui::Palette`, done. Later an LVGL theme or style set so that switching theme doesn't require rebuilding screens |
| `NumericEntryWindow` | `lv_keyboard` (number mode) or a custom keypad on the round layout |
| `VisualRollerList` | `lv_roller` |
| `VisualCircularList` prototype | A custom arc-based rotary selector, which suits the round screen |
| `Telemetry` per window | One persistent `EspNowLink` owned by comms. Screens subscribe to a robot's telemetry model |
| Timers 0/1/2 | `lv_timer`s inside the LVGL task |

## Suggested milestones

1. ✅ **Bring-up:** display, touch, backlight, buzzer, battery on a test screen.
2. ✅ **Nav framework** (`main/ui/nav/`): chains, stack, edge swipes, edge hints and page dots, screensaver.
   Admin window with battery readout. Diagnostics window. Placeholder robot chain and Choose menus.
   - Theme picker: `theme-*.json` files in `data/` (the old URC's format) are loaded from SPIFFS. The choice
     is saved in NVS.
   - Real robot photos in the robot chain.
3. ✅ ESP-NOW link plus a robot telemetry model (`components/comms`), mission picker and the Roz/Pendu run screen. Tested both ways against a GEEK bridge and `tools/robot_sim.py`. Not yet tried against a real robot's `urc_peer`, which needs URC-LARGE's MAC.
4. Robot chain with image pages and Choose menus.
5. Pendu PID screen and Roz/Pendu mission run screens.
6. Rover run screen and cone map.
7. Power: backlight fade, light sleep with wake on touch INT.
8. Optional: on-device web server for waypoints, and the IMU and RTC.
