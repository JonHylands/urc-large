// The backdrop for "choose this" windows (menu cards, mission cards, the
// admin chain): a vertical gradient, lit a little from the top and tinted
// with an accent colour, fading to the theme's background at the bottom.
//
// The panel is RGB565, where a slow dark gradient would show as wide bands
// (blue has only ~8 steps across it), so the gradient is rendered once per
// accent with 8x8 ordered dithering, into a 96 x 480 strip (90 KB, PSRAM)
// that is tiled across the screen.
#pragma once

#include <functional>

#include "lvgl.h"
#include "ui/draw.h"

namespace ui::backdrop {

// The dithered gradient for `accent`, built on first use. nullptr if out of
// memory. LVGL task only.
const lv_image_dsc_t* get(lv_color_t accent);

// Use it as `screen`'s background.
void apply(lv_obj_t* screen, lv_color_t accent);

// A full-screen image of the backdrop with `paint`'s drawing baked into it,
// for a page whose background has parts that never change (the radar's
// heading ring). It is opaque, so LVGL starts each redraw from it rather than
// from the screen, and a redraw costs one copy instead of the gradient plus
// every static shape on it. It takes 450 KB of PSRAM, so it exists only while
// the screen is shown: rendered (about 25 ms) when the screen starts loading,
// freed once it has finished sliding out. Until then, or if there's no memory
// for it, the screen has the plain backdrop. Painted in screen coordinates.
void bake(lv_obj_t* screen, lv_color_t accent, const std::function<void(const draw::Painter&)>& paint);

// Free every gradient, so the next get() renders it for the current theme.
// Only once no screen uses them: Navigator::rebuild_all() calls it after
// discarding all screens.
void clear();

}  // namespace ui::backdrop
