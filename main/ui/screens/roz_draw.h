// Roz's screens (run and sensors): their sizes and colours, and drawing
// helpers on top of ui/draw.h.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "lvgl.h"
#include "ui/draw.h"
#include "ui/theme.h"

namespace ui::roz_draw {

using namespace ui::draw;

inline constexpr int32_t kC = 240;          // screen centre
inline constexpr float kRangeMaxMm = 1300;   // the range sensors' short mode
inline constexpr float kConeMax = 130;       // px for a cone at full range
inline constexpr float kConeHalf = 13.5f;    // the sensors' 27 degree cones
inline constexpr float kObstacleMm = 250;    // Roz's FRONT/SIDE_SENSOR_OBSTACLE
inline constexpr float kNearMm = 500;

// Design colours not in the theme palette.
inline const lv_color_t kRoz = lv_color_hex(0x2196F3);
inline const lv_color_t kSky = lv_color_hex(0x123A52);
inline const lv_color_t kGround = lv_color_hex(0x3A2A1C);

inline lv_color_t range_color(float mm) {
    const Palette& p = palette();
    if (mm < kObstacleMm) return p.alert;
    if (mm < kNearMm) return p.warning;
    return p.good;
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
