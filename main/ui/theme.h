// Colour roles carried over from the MicroPython URC (theme-*.json).
#pragma once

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
};

const Palette& palette();
void use_modern_dark();
void use_modern_light();

}  // namespace ui
