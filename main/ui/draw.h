// Drawing helpers for custom-drawn screens: the instrument look's colours
// (dark panels, tick rings, light text), a Painter for LV_EVENT_DRAW_MAIN
// callbacks, and label helpers.
#pragma once

#include <algorithm>
#include <cmath>

#include "lvgl.h"
#include "ui/theme.h"

namespace ui::draw {

// The instrument look's colours, from the theme (ui/theme.h). References
// into the live palette, so they follow a theme change; screens built
// after it pick up the new values.
inline const lv_color_t& kText = palette().text;
inline const lv_color_t& kDim = palette().dim;
inline const lv_color_t& kConeBg = palette().panel;
inline const lv_color_t& kConeBgEdge = palette().panel_edge;
inline const lv_color_t& kRing = palette().ring;
inline const lv_color_t& kTickMajor = palette().tick;
inline const lv_color_t& kTickMinor = palette().tick_minor;
inline const lv_color_t& kGrid = palette().grid;

inline constexpr float kDegToRad = float(M_PI) / 180.0f;

// `f` of the way from a to b (0 = a, 1 = b).
inline lv_color_t mix(lv_color_t a, lv_color_t b, float f) {
    auto ch = [f](uint8_t x, uint8_t y) { return uint8_t(std::lround(x + (y - x) * f)); };
    return lv_color_make(ch(a.red, b.red), ch(a.green, b.green), ch(a.blue, b.blue));
}

// An accent made easier to read as text on the theme's background: lighter
// on dark themes, darker on light ones (the cards' status lines).
inline lv_color_t tint(lv_color_t accent) {
    return current_theme().dark ? mix(accent, lv_color_white(), 0.4f) : mix(accent, lv_color_black(), 0.3f);
}

// Screen point at `angle` degrees (0 = up, clockwise) and `r` px from `o`.
inline lv_point_t polar(lv_point_t o, float angle, float r) {
    const float a = angle * kDegToRad;
    return {o.x + int32_t(std::lround(r * std::sin(a))), o.y - int32_t(std::lround(r * std::cos(a)))};
}

inline float wrap360(float a) {
    a = std::fmod(a, 360.0f);
    return a < 0 ? a + 360.0f : a;
}

// ---- drawing helpers (screen coordinates; `o` adds the object's origin) ----

struct Painter {
    lv_layer_t* layer;
    lv_point_t o;  // the drawing object's top-left on screen (it moves during screen animations)

    lv_point_t at(lv_point_t p) const { return {p.x + o.x, p.y + o.y}; }

    // An arc band: our angles (0 = up, clockwise) -> LVGL's (0 = 3 o'clock).
    void arc(lv_point_t c, int32_t r, int32_t width, float a0, float a1, lv_color_t col, lv_opa_t opa = LV_OPA_COVER,
             bool rounded = false) const {
        if (r <= 0 || width <= 0) return;
        lv_draw_arc_dsc_t d;
        lv_draw_arc_dsc_init(&d);
        d.center = at(c);
        d.radius = uint16_t(r);
        d.width = std::min(width, r);
        d.start_angle = int32_t(std::lround(wrap360(a0 - 90)));
        d.end_angle = int32_t(std::lround(wrap360(a1 - 90)));
        if (d.start_angle == d.end_angle) return;
        d.color = col;
        d.opa = opa;
        d.rounded = rounded;
        lv_draw_arc(layer, &d);
    }

    // A filled sector.
    void wedge(lv_point_t c, float angle, float half, float r, lv_color_t col, lv_opa_t opa) const {
        arc(c, int32_t(r), int32_t(r), angle - half, angle + half, col, opa);
    }

    void line(lv_point_t a, lv_point_t b, lv_color_t col, int32_t w, lv_opa_t opa = LV_OPA_COVER) const {
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        const lv_point_t pa = at(a), pb = at(b);
        d.p1 = {pa.x, pa.y};
        d.p2 = {pb.x, pb.y};
        d.color = col;
        d.width = w;
        d.opa = opa;
        d.round_start = d.round_end = 1;
        lv_draw_line(layer, &d);
    }

    // A sector's outline: its arc and two radii.
    void wedge_outline(lv_point_t c, float angle, float half, float r, lv_color_t col, int32_t w) const {
        arc(c, int32_t(r) + w / 2, w, angle - half, angle + half, col);
        line(c, polar(c, angle - half, r), col, w);
        line(c, polar(c, angle + half, r), col, w);
    }

    // A dashed arc: short arcs `dash` degrees long, `dash` apart.
    void dashed_arc(lv_point_t c, int32_t r, float a0, float a1, float dash, lv_color_t col, lv_opa_t opa) const {
        for (float a = a0; a < a1; a += 2 * dash) arc(c, r + 1, 2, a, std::min(a + dash, a1), col, opa);
    }

    void triangle(lv_point_t a, lv_point_t b, lv_point_t c, lv_color_t col, lv_opa_t opa = LV_OPA_COVER) const {
        lv_draw_triangle_dsc_t d;
        lv_draw_triangle_dsc_init(&d);
        const lv_point_t pa = at(a), pb = at(b), pc = at(c);
        d.p[0] = {pa.x, pa.y};
        d.p[1] = {pb.x, pb.y};
        d.p[2] = {pc.x, pc.y};
        d.color = col;
        d.opa = opa;
        lv_draw_triangle(layer, &d);
    }

    void disc(lv_point_t c, int32_t r, lv_color_t fill, lv_opa_t opa = LV_OPA_COVER, int32_t border = 0,
              lv_color_t border_col = lv_color_black()) const {
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = LV_RADIUS_CIRCLE;
        d.bg_color = fill;
        d.bg_opa = opa;
        d.border_width = border;
        d.border_color = border_col;
        const lv_point_t p = at(c);
        const lv_area_t a = {p.x - r, p.y - r, p.x + r, p.y + r};
        lv_draw_rect(layer, &d, &a);
    }

    void square(lv_point_t c, int32_t half, lv_color_t col, int32_t border) const {
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_opa = LV_OPA_TRANSP;
        d.border_width = border;
        d.border_color = col;
        const lv_point_t p = at(c);
        const lv_area_t a = {p.x - half, p.y - half, p.x + half, p.y + half};
        lv_draw_rect(layer, &d, &a);
    }

    // An image centred on c, scaled by `scale` (256 = 1:1).
    void image(const lv_image_dsc_t* src, lv_point_t c, int32_t scale = 256, lv_opa_t opa = LV_OPA_COVER) const {
        if (!src) return;
        lv_draw_image_dsc_t d;
        lv_draw_image_dsc_init(&d);
        d.src = src;
        d.scale_x = d.scale_y = scale;
        const int32_t w = int32_t(src->header.w), h = int32_t(src->header.h);
        d.pivot = {w / 2, h / 2};
        d.opa = opa;
        const lv_point_t p = at(c);
        const lv_area_t a = {p.x - w / 2, p.y - h / 2, p.x - w / 2 + w - 1, p.y - h / 2 + h - 1};
        lv_draw_image(layer, &d, &a);
    }

    void text(lv_point_t c, const char* s, const lv_font_t* font, lv_color_t col) const {
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.text = s;
        d.font = font;
        d.color = col;
        d.align = LV_TEXT_ALIGN_CENTER;
        const lv_point_t p = at(c);
        const int32_t h = lv_font_get_line_height(font);
        const lv_area_t a = {p.x - 40, p.y - h / 2, p.x + 40, p.y + h / 2};
        lv_draw_label(layer, &d, &a);
    }
};

inline Painter painter_for(lv_event_t* e) {
    lv_obj_t* obj = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    return {lv_event_get_layer(e), {a.x1, a.y1}};
}

// A full-screen, non-clickable object that paints with `cb` (taps fall through
// to the screen, which toggles pause).
inline lv_obj_t* make_canvas(lv_obj_t* parent, lv_event_cb_t cb, void* user) {
    lv_obj_t* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, 480, 480);
    lv_obj_set_pos(obj, 0, 0);
    lv_obj_set_clickable(obj, false);
    lv_obj_add_event_cb(obj, cb, LV_EVENT_DRAW_MAIN, user);
    return obj;
}

inline lv_obj_t* make_label(lv_obj_t* parent, const lv_font_t* font, lv_color_t col) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, col, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

// Centre a label on a point (labels size to their text).
inline void place(lv_obj_t* l, lv_point_t c) {
    lv_obj_update_layout(l);
    lv_obj_set_pos(l, c.x - lv_obj_get_width(l) / 2, c.y - lv_obj_get_height(l) / 2);
}

}  // namespace ui::draw
