# URC-LARGE

A new version of the Universal Robot Controller (URC), written in C++ with LVGL 9, for the
[Waveshare ESP32-S3-Touch-LCD-2.1](https://www.waveshare.com/esp32-s3-touch-lcd-2.1.htm)
(480×480 round touch display).

The predecessor is the MicroPython URC in `../urc` (240×240 GC9A01).

## Status

Bring-up only. The firmware initialises the board and shows a test screen with these checks:

- **Edge ring:** should sit on the bezel.
- **R/G/B swatches:** check the colour order.
- **Touch dot and coordinates:** check touch mapping and orientation.
- **Backlight slider and BEEP button.**
- **Battery voltage and free memory.**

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
main/lvgl_port.*    LVGL glue: direct-mode double buffering, vsync-synced swaps, touch indev, task + lock
main/ui/            Themes, images, nav framework (nav/), windows (screens/)
data/               Files for the storage partition (theme-*.json)
assets/, tools/     Robot photos and the script that crops them
docs/hardware.md    Pin map, timings and board gotchas
docs/porting-plan.md  What the old URC does and how it maps to this codebase
```

## Themes

The themes are `data/theme-*.json` files, in the same format as the MicroPython URC. To add one, put a new
file in `data/` and run `idf.py flash`; it then shows up on the THEMES screen. The format is described at
the top of `main/ui/theme.h`.

## Threading

LVGL runs in its own task on core 1. Any other task must hold `gfx::Lock` while touching LVGL objects.
