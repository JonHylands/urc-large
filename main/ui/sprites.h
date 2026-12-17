// Static shapes pre-rendered into small images. LVGL's software renderer
// builds an arc's masks again for every dirty area it crosses; an image of
// the same arc is just blended. The edge arcs drawn this way cost a tenth of
// what lv_arc widgets did on the radar page.
#pragma once

#include "lvgl.h"

namespace ui::sprites {

// An image object on `parent` showing an anti-aliased arc band around `c`
// (in `parent`'s coordinates): `width` px wide inside radius `r`, from
// `a0` to `a1` degrees in LVGL's convention (0 = 3 o'clock, clockwise),
// optionally with round ends. Its pixels (ARGB8888, PSRAM) are freed with
// the object. nullptr if out of memory. LVGL task only.
lv_obj_t* arc(lv_obj_t* parent, lv_point_t c, int32_t r, int32_t width, int32_t a0, int32_t a1, lv_color_t color,
              lv_opa_t opa, bool rounded);

}  // namespace ui::sprites
