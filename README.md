# URC-LARGE

A new version of the Universal Robot Controller (URC), written in C++ with LVGL 9, for the
[Waveshare ESP32-S3-Touch-LCD-2.1](https://www.waveshare.com/esp32-s3-touch-lcd-2.1.htm)
(480×480 round touch display).

The predecessor is the MicroPython URC in `../urc` (240×240 GC9A01).

## Status

Working so far:

- **Navigation:** edge swipes between windows, swipe up to go back, screensaver.
- **Admin, themes and diagnostics:** themes come from JSON files; diagnostics covers touch, colour, backlight, buzzer, battery and memory.
- **Robots:** a photo page for each robot and its menu.
- **Missions:** a run screen that shows live telemetry over ESP-NOW and sends the old URC's mission commands.

Not ported yet: PID, sensors, motors, servos and the Crawler's cone map.

## Robot link

Each robot's MAC goes in `main/secrets.h`, which git ignores. Copy `main/secrets.example.h` to create it.

To test without a robot, use an ESP32-S3-GEEK running `peer/geek_bridge.py` as its `main.py`. It passes ESP-NOW packets to and from USB serial. Point the robots' MACs at the GEEK, then run:

    python3 tools/robot_sim.py pendu      # or roz, crawler

`tools/robot_sim.py` plays the robot: it sends telemetry and answers mission and PID commands.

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
main/robots.*       The robot list: photos, MACs, menus, missions
main/lvgl_port.*    LVGL glue: direct-mode double buffering, vsync-synced swaps, touch indev, task + lock
main/ui/            Themes, images, nav framework (nav/), windows (screens/)
data/               Files for the storage partition (theme-*.json)
assets/, tools/     Robot photos, the script that crops them, robot simulator
peer/               GEEK ESP-NOW bridge for the simulator
docs/hardware.md    Pin map, timings and board gotchas
docs/porting-plan.md  What the old URC does and how it maps to this codebase
```

## Themes

The themes are `data/theme-*.json` files, in the same format as the MicroPython URC. To add one, put a new
file in `data/` and run `idf.py flash`; it then shows up on the THEMES screen. The format is described at
the top of `main/ui/theme.h`.

## Threading

LVGL runs in its own task on core 1. Any other task must hold `gfx::Lock` while touching LVGL objects.
