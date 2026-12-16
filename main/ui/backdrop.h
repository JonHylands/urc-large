// The backdrop for "choose this" windows (menu cards, mission cards, the
// admin chain): a vertical gradient, lit a little from the top and tinted
// with an accent colour, fading to the theme's background at the bottom.
//
// The panel is RGB565, where a slow dark gradient would show as wide bands
// (blue has only ~8 steps across it), so the gradient is rendered once per
// accent with 8x8 ordered dithering, into a 32 x 480 strip (30 KB, PSRAM)
// that is tiled across the screen.
#pragma once

#include "lvgl.h"

namespace ui::backdrop {

// The dithered gradient for `accent`, built on first use. nullptr if out of
// memory. LVGL task only.
const lv_image_dsc_t* get(lv_color_t accent);

// Use it as `screen`'s background.
void apply(lv_obj_t* screen, lv_color_t accent);

// Free every gradient, so the next get() renders it for the current theme.
// Only once no screen uses them: Navigator::rebuild_all() calls it after
// discarding all screens.
void clear();

}  // namespace ui::backdrop
