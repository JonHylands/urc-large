// A description shown over a window: the screen dims and a panel in the
// accent colour shows a title and its text. A tap anywhere closes it, and
// edge swipes are blocked while it's open (Navigator::set_modal).
#pragma once

#include <string>

#include "lvgl.h"

namespace ui {

// Open it on `screen` (a window's screen). Returns the overlay object; it
// deletes itself when tapped.
lv_obj_t* show_info(lv_obj_t* screen, const std::string& title, const std::string& text, lv_color_t accent);

// A small dim "i" in a circle, centred on `c`: marks a title that can be
// tapped for its description.
lv_obj_t* make_info_glyph(lv_obj_t* parent, lv_point_t c, lv_color_t color);

}  // namespace ui
