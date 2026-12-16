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
- The Rover run screen only listens, and pauses via physical trigger pins (15/16).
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
components/comms/   EspNowLink: peers from NVS/secrets, JSON (cJSON) encode/decode,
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

1. **Bring-up** (this commit): display, touch, backlight, buzzer, battery on a test screen.
2. Nav framework, theme, and the Admin/Theme chain with a battery readout.
3. `EspNowLink` plus a robot telemetry model, tested against the existing `urc_peer` bridge.
4. Robot chain with image pages and Choose menus.
5. Pendu PID screen and Roz/Pendu mission run screens.
6. Rover run screen, cone map and trigger pins.
   - The old trigger pins 15/16 are **taken** on this board (I2C SDA and touch INT). New GPIOs are
     needed, from the header: GPIO0, 19 or 20. GPIO43/44 are also there, but they carry the console
     while Type-C is connected.
7. Power: screensaver, backlight fade, light sleep with wake on touch INT.
8. Optional: on-device web server for waypoints, and the IMU and RTC.
