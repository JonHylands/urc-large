# URC-LARGE

A new version of the Universal Robot Controller (URC), written in C++ with LVGL 9, for the
[Waveshare ESP32-S3-Touch-LCD-2.1](https://www.waveshare.com/esp32-s3-touch-lcd-2.1.htm)
(480×480 round touch display).

The predecessor is the MicroPython URC in `../urc` (240×240 GC9A01).

<table>
  <tr>
    <td align="center" valign="middle"><img src="docs/images/urc-roz-ranges.png" width="360" alt="Roz's SENSORS ranges page on the URC"></td>
    <td align="center"><img src="docs/images/web-roz-ranges-phone.png" height="560" alt="The same page in the web URC on a phone"></td>
  </tr>
  <tr>
    <td align="center">Roz's SENSORS screen, ranges page, on the URC</td>
    <td align="center">The same page in the web URC, on a phone</td>
  </tr>
</table>

## Status

Working so far:

- **Navigation:** edge swipes between windows, swipe up to go back, screensaver.
- **Admin, themes and diagnostics:** themes come from JSON files; diagnostics covers touch, colour, backlight, buzzer, battery and memory.
- **Robots:** a photo page for each robot. Its menu is a chain of cards: each card shows a live preview
  in a ticked dial (a route, range cones, servo temperatures) and a status line. Swipe between the cards and tap one to open it.
- **Backdrop:** windows where you choose something (the menu cards, mission cards, admin and themes) sit on a gradient
  tinted with the robot's colour. It is dithered, because RGB565 would otherwise show bands (`main/ui/backdrop.h`).
- **Missions:** the robot describes them. When its menu opens, the URC asks for its mission categories (Normal, Calibration, ...), each with an accent colour. Opening a category asks for its missions, each with a description (tap the title) and the run screen it uses. The run screens are a fixed set here (`main/ui/screens/run_screens.h`): the generic telemetry screen, Roz's radar/map/body, and a two-page calibration screen. A robot that doesn't answer gets a single Sample mission that sends nothing. Packets longer than ESP-NOW's 250 bytes are split and joined automatically.
- **Roz:** its own run screens (radar, map, body; tap to pause, swipe up and hold to end) and a
  SENSORS screen: ranges, range history, IMU, flow, power and button, and servos (Roz drawn in its
  real pose, temperatures, torque on/off). The packets are listed in `components/comms/include/comms/link.h`.

Not ported, and not planned for now (only Roz is being worked on): PID, the other robots' sensors, motors and the Crawler's cone map.

## Protocol

Every packet between a URC and a robot is defined once, in
`protocol/urc_protocol.schema.json` (JSON Schema). The reference, `docs/protocol.md`, is
generated from it. `protocol/urc_protocol.py` checks packets against it: run it on a single
packet, a log (`log FILE`) or the schema's own examples. The simulator warns about any packet
that doesn't match, and so do the dev console's `rx`/`tx` and `log 10 check`. Roz keeps an
identical copy of both files. To change the protocol, edit the schema, then:

    python3 protocol/urc_protocol.py docs docs/protocol.md
    cp protocol/urc_protocol.py protocol/urc_protocol.schema.json ../Roz/python/roz/
    python3 -m unittest discover -s protocol

## Robot link

Each robot's MAC goes in `data/robots.json`, which git ignores. Copy `data/robots.example.json` to create it. `idf.py flash` writes it to the URC's `/data` partition, which is read at boot.

To test without a robot, use an ESP32-S3-GEEK running `peer/geek_bridge.py` as its `main.py`. It passes ESP-NOW packets to and from USB serial. Point the robots' MACs at the GEEK, then run:

    python3 tools/robot_sim.py pendu      # or roz, crawler

`tools/robot_sim.py` plays the robot: it sends telemetry and answers mission and PID commands.
Its Roz also serves the SENSORS screen.

## Web URC

`web/` is the same UI in a browser, for a phone or tablet. It talks to the robot's
computer directly over WiFi, with no ESP32 bridge in between. Roz's Pi serves it on port 8080. To test it
without a robot, run `python3 tools/robot_sim.py roz --web`. See `web/README.md`.

## Dev console

`main/devconsole.cpp` listens on the USB serial port. `tools/urc_console.py` uses it to take
screenshots, send taps, swipes and holds, and inject packets as if a robot had sent them (`rx`).
This lets you test screens without a robot:

    python3 tools/urc_console.py snap shot.png
    python3 tools/urc_console.py do "tap 240 200" "sleep 1" "snap a.png"
    python3 tools/urc_console.py rx ROZ '{"type":"sensors","rv":11.6}'

## Build

Requires ESP-IDF **v5.5** (installed at `~/esp/esp-idf`; cmake and ninja come from `idf_tools.py install cmake ninja`). LVGL 9.6+.

```sh
. ~/esp/esp-idf/export.sh
idf.py set-target esp32s3      # first time only
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

The Type-C port shows up as the ESP32-S3's native USB-Serial/JTAG (`/dev/ttyACM0`). Your user must be
in the `dialout` group to open it.

LVGL is pulled in by the IDF Component Manager (`main/idf_component.yml`). LVGL options are set as
Kconfig values in `sdkconfig.defaults`. After changing that file, delete `sdkconfig` and rebuild.

## Layout

```
components/board/   Board support: I2C, TCA9554, ST7701S + RGB panel, CST820, backlight, battery
components/comms/   ESP-NOW link and per-robot telemetry (old URC JSON protocol)
main/robots.*       The robot list: photos, MACs, menus (missions come from the robots)
main/lvgl_port.*    LVGL glue: direct-mode double buffering, vsync-synced swaps, touch indev, task + lock
main/ui/            Themes, images, nav framework (nav/), windows (screens/)
data/               Files for the storage partition (theme-*.json)
assets/, tools/     Robot photos and the script that crops them, the top-down Roz drawings
                    (make_roz_topdown.py), robot simulator, dev console client
peer/               GEEK ESP-NOW bridge for the simulator, robots' bridge (urc_peer)
web/                The web URC (phone/tablet) and its server, urc_web.py
docs/hardware.md    Pin map, timings and board gotchas
docs/porting-plan.md  What the old URC does and how it maps to this codebase
```

## Themes

The themes are `data/theme-*.json` files, in the same format as the MicroPython URC. To add one, put a new
file in `data/` and run `idf.py flash`; it then shows up on the THEMES screen. The format is described at
the top of `main/ui/theme.h`.

## Threading

LVGL runs in its own task on core 1. Any other task must hold `gfx::Lock` while touching LVGL objects.
