// Drawing helpers for custom-drawn screens: the instrument look's colours
// (dark panels, tick rings, light text), a Painter for LV_EVENT_DRAW_MAIN
// callbacks, and label helpers.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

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

    // Whether anything drawn in `a` (absolute) can show in the area being
    // redrawn. LVGL redraws each dirty area separately and makes, queues and
    // dispatches a draw task for every call, even one that misses the area
    // entirely, so every helper here skips those itself: on the radar page
    // that halved the cost of the heading ring.
    bool visible(const lv_area_t& a) const {
        const lv_area_t& clip = layer->_clip_area;
        return a.x1 <= clip.x2 && a.x2 >= clip.x1 && a.y1 <= clip.y2 && a.y2 >= clip.y1;
    }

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
        lv_area_t box;
        lv_draw_arc_get_area(d.center.x, d.center.y, d.radius, d.start_angle, d.end_angle, d.width, rounded, &box);
        if (!visible(box)) return;
        d.color = col;
        d.opa = opa;
        d.rounded = rounded;
        lv_draw_arc(layer, &d);
    }

    // A filled sector.
    void wedge(lv_point_t c, float angle, float half, float r, lv_color_t col, lv_opa_t opa = LV_OPA_COVER) const {
        arc(c, int32_t(r), int32_t(r), angle - half, angle + half, col, opa);
    }

    void line(lv_point_t a, lv_point_t b, lv_color_t col, int32_t w, lv_opa_t opa = LV_OPA_COVER) const {
        const lv_point_t pa = at(a), pb = at(b);
        const lv_area_t box = {std::min(pa.x, pb.x) - w, std::min(pa.y, pb.y) - w, std::max(pa.x, pb.x) + w,
                               std::max(pa.y, pb.y) + w};
        if (!visible(box)) return;
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.p1 = {pa.x, pa.y};
        d.p2 = {pb.x, pb.y};
        d.color = col;
        d.width = w;
        d.opa = opa;
        d.round_start = d.round_end = 1;
        lv_draw_line(layer, &d);
    }

    // A line through `pts`, simplified first (Douglas-Peucker): points
    // within `tolerance` px of the line through their neighbours are dropped,
    // so a steady or smooth trace is a few long segments instead of one per
    // sample. Each segment costs ~70 us whatever its length (LVGL's set-up
    // per line), so a 100-sample trace drew in ~8 ms; most now take ~1.
    void polyline(const std::vector<lv_point_t>& pts, lv_color_t col, int32_t w, lv_opa_t opa = LV_OPA_COVER,
                  float tolerance = 0.5f) const {
        const size_t n = pts.size();
        if (n < 2) return;
        std::vector<bool> keep(n, false);
        keep[0] = keep[n - 1] = true;
        std::vector<std::pair<size_t, size_t>> todo = {{0, n - 1}};
        while (!todo.empty()) {
            const auto [a, b] = todo.back();
            todo.pop_back();
            if (b <= a + 1) continue;
            const float ax = float(pts[a].x), ay = float(pts[a].y);
            const float dx = float(pts[b].x) - ax, dy = float(pts[b].y) - ay;
            const float len = std::sqrt(dx * dx + dy * dy);
            float worst = -1;
            size_t at = a;
            for (size_t i = a + 1; i < b; ++i) {
                const float px = float(pts[i].x) - ax, py = float(pts[i].y) - ay;
                const float d = len > 0 ? std::fabs(px * dy - py * dx) / len : std::sqrt(px * px + py * py);
                if (d > worst) worst = d, at = i;
            }
            if (worst > tolerance) {
                keep[at] = true;
                todo.push_back({a, at});
                todo.push_back({at, b});
            }
        }
        size_t prev = 0;
        for (size_t i = 1; i < n; ++i) {
            if (!keep[i]) continue;
            line(pts[prev], pts[i], col, w, opa);
            prev = i;
        }
    }

    // A dashed line: `dash` px on, `gap` px off. (LVGL's own dashes work only
    // on horizontal and vertical lines.)
    void dashed_line(lv_point_t a, lv_point_t b, lv_color_t col, int32_t w, float dash, float gap) const {
        const float dx = float(b.x - a.x), dy = float(b.y - a.y);
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len < 1) return;
        const float ux = dx / len, uy = dy / len;
        for (float t = 0; t < len; t += dash + gap) {
            const float e = std::min(t + dash, len);
            line({a.x + int32_t(std::lround(ux * t)), a.y + int32_t(std::lround(uy * t))},
                 {a.x + int32_t(std::lround(ux * e)), a.y + int32_t(std::lround(uy * e))}, col, w);
        }
    }

    // A sector's outline: its arc and two radii.
    void wedge_outline(lv_point_t c, float angle, float half, float r, lv_color_t col, int32_t w) const {
        arc(c, int32_t(r) + w / 2, w, angle - half, angle + half, col);
        line(c, polar(c, angle - half, r), col, w);
        line(c, polar(c, angle + half, r), col, w);
    }

    // A full ring `width` wide inside radius r: drawn as a circle's border,
    // which costs half what the same band does as arcs.
    void ring(lv_point_t c, int32_t r, int32_t width, lv_color_t col, lv_opa_t opa = LV_OPA_COVER) const {
        const lv_point_t p = at(c);
        const lv_area_t a = {p.x - r, p.y - r, p.x + r, p.y + r};
        const lv_area_t& clip = layer->_clip_area;
        // Nothing to do if the area being redrawn is inside the ring's hole.
        const int32_t in = r - width - 1;
        const int32_t dx = std::max(std::abs(clip.x1 - p.x), std::abs(clip.x2 - p.x));
        const int32_t dy = std::max(std::abs(clip.y1 - p.y), std::abs(clip.y2 - p.y));
        if (!visible(a) || (in > 0 && dx * dx + dy * dy < in * in)) return;
        lv_draw_border_dsc_t d;
        lv_draw_border_dsc_init(&d);
        d.color = col;
        d.opa = opa;
        d.width = width;
        d.radius = LV_RADIUS_CIRCLE;
        lv_draw_border(layer, &d, &a);
    }

    // A dashed arc: short arcs `dash` degrees long, `dash` apart.
    void dashed_arc(lv_point_t c, int32_t r, float a0, float a1, float dash, lv_color_t col, lv_opa_t opa) const {
        for (float a = a0; a < a1; a += 2 * dash) arc(c, r + 1, 2, a, std::min(a + dash, a1), col, opa);
    }

    void triangle(lv_point_t a, lv_point_t b, lv_point_t c, lv_color_t col, lv_opa_t opa = LV_OPA_COVER) const {
        const lv_point_t pa = at(a), pb = at(b), pc = at(c);
        const lv_area_t box = {std::min({pa.x, pb.x, pc.x}) - 1, std::min({pa.y, pb.y, pc.y}) - 1,
                               std::max({pa.x, pb.x, pc.x}) + 1, std::max({pa.y, pb.y, pc.y}) + 1};
        if (!visible(box)) return;
        lv_draw_triangle_dsc_t d;
        lv_draw_triangle_dsc_init(&d);
        d.p[0] = {pa.x, pa.y};
        d.p[1] = {pb.x, pb.y};
        d.p[2] = {pc.x, pc.y};
        d.color = col;
        d.opa = opa;
        lv_draw_triangle(layer, &d);
    }

    // A one-pixel-high fill from x0 to x1 (inclusive) on row y.
    void span(int32_t x0, int32_t x1, int32_t y, lv_color_t col) const {
        const lv_area_t a = {x0 + o.x, y + o.y, x1 + o.x, y + o.y};
        if (!visible(a)) return;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = col;
        lv_draw_rect(layer, &d, &a);
    }

    void disc(lv_point_t c, int32_t r, lv_color_t fill, lv_opa_t opa = LV_OPA_COVER, int32_t border = 0,
              lv_color_t border_col = lv_color_black()) const {
        const lv_point_t p = at(c);
        const lv_area_t a = {p.x - r, p.y - r, p.x + r, p.y + r};
        if (!visible(a)) return;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = LV_RADIUS_CIRCLE;
        d.bg_color = fill;
        d.bg_opa = opa;
        d.border_width = border;
        d.border_color = border_col;
        lv_draw_rect(layer, &d, &a);
    }

    void square(lv_point_t c, int32_t half, lv_color_t col, int32_t border) const {
        const lv_point_t p = at(c);
        const lv_area_t a = {p.x - half, p.y - half, p.x + half, p.y + half};
        if (!visible(a)) return;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_opa = LV_OPA_TRANSP;
        d.border_width = border;
        d.border_color = col;
        lv_draw_rect(layer, &d, &a);
    }

    // An image centred on c, scaled by `scale` (256 = 1:1).
    void image(const lv_image_dsc_t* src, lv_point_t c, int32_t scale = 256, lv_opa_t opa = LV_OPA_COVER) const {
        if (!src) return;
        const int32_t w = int32_t(src->header.w), h = int32_t(src->header.h);
        const lv_point_t p = at(c);
        const lv_area_t a = {p.x - w / 2, p.y - h / 2, p.x - w / 2 + w - 1, p.y - h / 2 + h - 1};
        // The scaled image is drawn around the same centre.
        const int32_t sw = w * scale / 512 + 1, sh = h * scale / 512 + 1;
        if (!visible({p.x - sw, p.y - sh, p.x + sw, p.y + sh})) return;
        lv_draw_image_dsc_t d;
        lv_draw_image_dsc_init(&d);
        d.src = src;
        d.scale_x = d.scale_y = scale;
        d.pivot = {w / 2, h / 2};
        d.opa = opa;
        lv_draw_image(layer, &d, &a);
    }

    void text(lv_point_t c, const char* s, const lv_font_t* font, lv_color_t col) const {
        const lv_point_t p = at(c);
        const int32_t h = lv_font_get_line_height(font);
        const lv_area_t a = {p.x - 40, p.y - h / 2, p.x + 40, p.y + h / 2};
        if (!visible(a)) return;
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.text = s;
        d.font = font;
        d.color = col;
        d.align = LV_TEXT_ALIGN_CENTER;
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

// Setters that leave the object alone when the value hasn't changed. LVGL
// redraws an object whenever its text or a style is set, even to the value
// it already has, so pages refreshed on a timer use these.
inline void set_text(lv_obj_t* label, const char* text) {
    const char* now = lv_label_get_text(label);
    if (!now || std::strcmp(now, text) != 0) lv_label_set_text(label, text);
}
inline void set_text_color(lv_obj_t* obj, lv_color_t c) {
    if (!lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), c)) lv_obj_set_style_text_color(obj, c, 0);
}
inline void set_bg_color(lv_obj_t* obj, lv_color_t c) {
    if (!lv_color_eq(lv_obj_get_style_bg_color(obj, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(obj, c, 0);
}
inline void set_border_color(lv_obj_t* obj, lv_color_t c) {
    if (!lv_color_eq(lv_obj_get_style_border_color(obj, LV_PART_MAIN), c)) lv_obj_set_style_border_color(obj, c, 0);
}

// Invalidate only the ring between radii r_in and r_out around `c` (screen
// coordinates, relative to `obj`'s origin), as horizontal bands, rather than
// the whole square around it. At most 20 areas: LVGL keeps 32
// (LV_INV_BUF_SIZE), and when they overflow it redraws the whole screen.
inline void invalidate_ring(lv_obj_t* obj, lv_point_t c, int32_t r_in, int32_t r_out) {
    lv_area_t o;
    lv_obj_get_coords(obj, &o);
    constexpr int32_t kBand = 48;
    for (int32_t y0 = c.y - r_out; y0 < c.y + r_out; y0 += kBand) {
        const int32_t y1 = std::min(y0 + kBand, c.y + r_out);
        // Nearest and farthest |dy| from the centre within this band.
        const int32_t near = (y0 <= c.y && y1 >= c.y) ? 0 : std::min(std::abs(y0 - c.y), std::abs(y1 - c.y));
        const int32_t far = std::max(std::abs(y0 - c.y), std::abs(y1 - c.y));
        const int32_t wo = int32_t(std::ceil(std::sqrt(float(r_out * r_out - near * near))));
        const int32_t wi = far < r_in ? int32_t(std::floor(std::sqrt(float(r_in * r_in - far * far)))) : 0;
        auto add = [&](int32_t x0, int32_t x1) {
            const lv_area_t a = {o.x1 + x0, o.y1 + y0, o.x1 + x1, o.y1 + y1 - 1};
            lv_obj_invalidate_area(obj, &a);
        };
        if (wi > 0) {
            add(c.x - wo, c.x - wi);
            add(c.x + wi, c.x + wo);
        } else {
            add(c.x - wo, c.x + wo);
        }
    }
}

// Invalidate `a` (relative to `obj`'s origin: screen coordinates for a
// full-screen object, even while the screen slides).
inline void invalidate_rect(lv_obj_t* obj, lv_area_t a) {
    lv_area_t o;
    lv_obj_get_coords(obj, &o);
    lv_area_move(&a, o.x1, o.y1);
    lv_obj_invalidate_area(obj, &a);
}

// Centre a label on a point (labels size to their text).
inline void place(lv_obj_t* l, lv_point_t c) {
    lv_obj_update_layout(l);
    lv_obj_set_pos(l, c.x - lv_obj_get_width(l) / 2, c.y - lv_obj_get_height(l) / 2);
}

}  // namespace ui::draw
