// Drawing helpers shared by Roz's screens (run and sensors): the design's
// colours, a Painter for custom-drawn objects, and label helpers.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "lvgl.h"
#include "ui/theme.h"

namespace ui::roz_draw {

inline constexpr int32_t kC = 240;          // screen centre
inline constexpr float kRangeMaxMm = 1300;   // the range sensors' short mode
inline constexpr float kConeMax = 130;       // px for a cone at full range
inline constexpr float kConeHalf = 13.5f;    // the sensors' 27 degree cones
inline constexpr float kObstacleMm = 250;    // Roz's FRONT/SIDE_SENSOR_OBSTACLE
inline constexpr float kNearMm = 500;

// Design colours not in the theme palette.
inline const lv_color_t kRing = lv_color_hex(0x1C2529);
inline const lv_color_t kTickMajor = lv_color_hex(0xB0BEC5);
inline const lv_color_t kTickMinor = lv_color_hex(0x546E7A);
inline const lv_color_t kConeBg = lv_color_hex(0x0E1A1F);
inline const lv_color_t kConeBgEdge = lv_color_hex(0x22343B);
inline const lv_color_t kDim = lv_color_hex(0x8A9BA3);
inline const lv_color_t kText = lv_color_hex(0xECEFF1);
inline const lv_color_t kGrid = lv_color_hex(0x122026);
inline const lv_color_t kRoz = lv_color_hex(0x2196F3);
inline const lv_color_t kSky = lv_color_hex(0x123A52);
inline const lv_color_t kGround = lv_color_hex(0x3A2A1C);

inline constexpr float kDegToRad = float(M_PI) / 180.0f;

// Screen point at `angle` degrees (0 = up, clockwise) and `r` px from `o`.
inline lv_point_t polar(lv_point_t o, float angle, float r) {
    const float a = angle * kDegToRad;
    return {o.x + int32_t(std::lround(r * std::sin(a))), o.y - int32_t(std::lround(r * std::cos(a)))};
}

inline float wrap360(float a) {
    a = std::fmod(a, 360.0f);
    return a < 0 ? a + 360.0f : a;
}

inline lv_color_t range_color(float mm) {
    const Palette& p = palette();
    if (mm < kObstacleMm) return p.alert;
    if (mm < kNearMm) return p.warning;
    return p.good;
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

inline std::string mm_text(float mm) {
    char buf[16];
    if (mm >= kRangeMaxMm) return "clear";
    std::snprintf(buf, sizeof(buf), "%.2f", mm / 1000.0f);
    return buf;
}

inline std::string metres_text(float mm) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), mm < 10000 ? "%.1f m" : "%.0f m", mm / 1000.0f);
    return buf;
}


// Artificial horizon in a disc of radius R at c (sky, then the ground below
// a line tilted by roll and shifted 3 px per degree of pitch: nose up lowers
// it), its rim, and the fixed aircraft symbol.
inline void draw_attitude(const Painter& p, lv_point_t c, int32_t R, float pitch, float roll) {
    const Palette& pal = palette();
    // Artificial horizon: sky disc, then the ground segment below a line
    // tilted by roll and shifted by pitch (3 px per degree).
    p.disc(c, R, kSky);
    const float off = std::max(-80.0f, std::min(80.0f, pitch * 3));
    const float ra = -roll * kDegToRad;              // horizon direction (screen)
    const float dx = std::cos(ra), dy = std::sin(ra);    // along the horizon
    const float nx = -dy, ny = dx;               // toward the ground (down)
    const float mx = c.x + nx * off, my = c.y + ny * off;    // horizon centre: nose up lowers it
    const float d = (mx - c.x) * nx + (my - c.y) * ny;       // distance of the line from the centre
    if (d < R) {
        const float half = std::sqrt(std::max(0.0f, float(R * R) - d * d));
        const float base = std::atan2(ny, nx);           // direction toward the ground
        const float span = std::acos(std::max(-1.0f, std::min(1.0f, d / R)));
        constexpr int kSteps = 24;
        lv_point_t prev = {int32_t(mx - dx * half), int32_t(my - dy * half)};
        const lv_point_t mid = {int32_t(std::lround(mx)), int32_t(std::lround(my))};
        for (int i = 0; i <= kSteps; ++i) {
        const float a = base + span - 2 * span * i / kSteps;
        const lv_point_t q = {c.x + int32_t(std::lround(R * std::cos(a))), c.y + int32_t(std::lround(R * std::sin(a)))};
        if (i > 0) p.triangle(mid, prev, q, kGround);
        prev = q;
        }
        p.line({int32_t(mx - dx * half), int32_t(my - dy * half)}, {int32_t(mx + dx * half), int32_t(my + dy * half)},
           kText, 2);
    }
    p.arc(c, R + 4, 4, 0, 180, lv_color_hex(0x37474F));
    p.arc(c, R + 4, 4, 180, 360, lv_color_hex(0x37474F));
    // The fixed aircraft symbol.
    p.line({c.x - 44, c.y}, {c.x - 14, c.y}, pal.title, 4);
    p.line({c.x - 14, c.y}, {c.x - 6, c.y + 8}, pal.title, 4);
    p.line({c.x + 44, c.y}, {c.x + 14, c.y}, pal.title, 4);
    p.line({c.x + 14, c.y}, {c.x + 6, c.y + 8}, pal.title, 4);
    p.disc(c, 3, pal.title);
}

}  // namespace ui::roz_draw
