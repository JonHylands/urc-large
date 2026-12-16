// Colour themes, loaded from theme-*.json files as on the MicroPython URC.
//
// To add a theme, drop a file named theme-<id>.json into the repo's data/
// folder and reflash (`idf.py flash` writes data/ to the storage partition):
//
//   {
//     "name": "modern_dark",
//     "colors": {
//       "background": [0, 0, 0],    "title": [255, 235, 59],
//       "label": [0, 188, 212],     "good_label": [76, 175, 80],
//       "warning_label": [255, 193, 7], "alert_label": [244, 67, 54],
//       "button": [96, 125, 139],   "list": [96, 125, 139],
//       "scroll": [0, 150, 136]
//     }
//   }
//
// The instrument-style screens (menu cards, Roz's screens) also use these
// optional colours; a theme that leaves them out gets a dark or a light set
// to match its background (see theme.cpp):
//
//     "text": [236, 239, 241],     "dim": [138, 155, 163],
//     "panel": [14, 26, 31],       "panel_edge": [34, 52, 59],
//     "ring": [28, 37, 41],        "tick": [176, 190, 197],
//     "tick_minor": [84, 110, 122], "grid": [18, 32, 38]
//
// Missing colours fall back to modern_dark's. Optional "dark": true/false
// picks LVGL's base widget styling; by default it follows the background's
// brightness. The chosen theme is saved in NVS and restored at boot.
#pragma once

#include <cstddef>
#include <string>

#include "lvgl.h"

namespace ui {

struct Palette {
    lv_color_t background;
    lv_color_t title;
    lv_color_t label;
    lv_color_t good;
    lv_color_t warning;
    lv_color_t alert;
    lv_color_t button;
    lv_color_t list;
    lv_color_t scroll;
    // Instrument screens:
    lv_color_t text;        // labels and readouts
    lv_color_t dim;         // captions, units, hints
    lv_color_t panel;       // dial faces, cone backgrounds, panels
    lv_color_t panel_edge;  // their edges, empty bars
    lv_color_t ring;        // a dial's rim
    lv_color_t tick;        // major ticks
    lv_color_t tick_minor;  // minor ticks
    lv_color_t grid;        // map grids
};

struct Theme {
    std::string id;     // from the file name: theme-<id>.json; saved in NVS
    std::string label;  // shown in the picker: "name" upper-cased, '_' -> ' '
    bool dark = true;
    Palette palette;
};

size_t theme_count();
const Theme& theme(size_t index);
const Theme& current_theme();
// The current theme's colours. Always the same object, updated in place by
// set_theme(), so references to its fields stay valid (ui/draw.h's k*).
const Palette& palette();

// Read theme-*.json from `dir` (falling back to a built-in modern_dark if
// there are none), restore the saved choice, and apply LVGL's base styling.
// Call once after gfx::start() and nvs_flash_init(), before building windows.
void load_themes(const char* dir);

// Switch theme and save it. Only affects objects built afterwards: follow
// with Navigator::rebuild_all(). Caller holds gfx::Lock.
void set_theme(size_t index);

}  // namespace ui
