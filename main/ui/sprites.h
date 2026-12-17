// Static shapes pre-rendered into small images. LVGL's software renderer
// builds an arc's masks again for every dirty area it crosses; an image of
// the same arc is just blended. The edge arcs drawn this way cost a tenth of
// what lv_arc widgets did on the radar page.
#pragma once

#include <functional>
#include <string>

#include "lvgl.h"
#include "ui/draw.h"

namespace ui::sprites {

// An image object on `parent` showing an anti-aliased arc band around `c`
// (in `parent`'s coordinates): `width` px wide inside radius `r`, from
// `a0` to `a1` degrees in LVGL's convention (0 = 3 o'clock, clockwise),
// optionally with round ends. Its pixels (ARGB8888, PSRAM) are freed with
// the object. nullptr if out of memory. LVGL task only.
lv_obj_t* arc(lv_obj_t* parent, lv_point_t c, int32_t r, int32_t width, int32_t a0, int32_t a1, lv_color_t color,
              lv_opa_t opa, bool rounded);

// A w x h ARGB8888 image (transparent where nothing is drawn) painted once
// with `paint`, which draws with (0, 0) at the image's top-left; cached under
// `key` until clear(). For static shapes drawn often, such as the tick ring
// on every card's dial. nullptr if out of memory. LVGL task only.
const lv_image_dsc_t* cached(const std::string& key, int32_t w, int32_t h,
                             const std::function<void(const draw::Painter&)>& paint);

// Free every cached image, once no screen uses them (their colours come from
// the theme): Navigator::rebuild_all() calls it with backdrop::clear().
void clear();

}  // namespace ui::sprites
