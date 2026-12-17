#include "ui/screens/card_previews.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "ui/sprites.h"
#include "ui/theme.h"

namespace ui::cards {

using namespace draw;

namespace {

constexpr const char* kBullet = "  \xE2\x80\xA2  ";  // " • "
constexpr const char* kDeg = "\xC2\xB0";            // °
constexpr int64_t kOnlineMs = 3000;

lv_point_t off(lv_point_t c, int32_t dx, int32_t dy) { return {c.x + dx, c.y + dy}; }

// ---- route ----

struct Pt {
    float x, y;
};

Pt bezier(Pt a, Pt b, Pt c, Pt d, float t) {
    const float u = 1 - t;
    return {u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
            u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y};
}

// The design's route, relative to the dial's centre: two cubic segments
// from the start (lower left) through a waypoint to the goal (upper right).
constexpr Pt kRoute[2][4] = {
    {{-72, 76}, {-54, 30}, {-10, 56}, {-2, 8}},
    {{-2, 8}, {6, -40}, {40, -38}, {60, -56}},
};

}  // namespace

CardPreview route() {
    return [](const Painter& p, lv_point_t c, lv_color_t accent) {
        // Faint grid.
        for (int gy = -2; gy <= 2; ++gy)
            for (int gx = -2; gx <= 2; ++gx) p.disc(off(c, gx * 30, gy * 30 - 10), 2, kConeBgEdge);

        // Dots every 9 px along the route; an arrowhead about 70% of the way.
        constexpr float kSpacing = 9;
        float carry = 0;
        Pt prev = kRoute[0][0];
        for (const auto& seg : kRoute) {
            for (int i = 1; i <= 40; ++i) {
                const Pt q = bezier(seg[0], seg[1], seg[2], seg[3], i / 40.0f);
                carry += std::hypot(q.x - prev.x, q.y - prev.y);
                if (carry >= kSpacing) {
                    carry = 0;
                    p.disc(off(c, int32_t(q.x), int32_t(q.y)), 2, accent);
                }
                prev = q;
            }
        }
        const Pt a = bezier(kRoute[1][0], kRoute[1][1], kRoute[1][2], kRoute[1][3], 0.45f);
        const Pt b = bezier(kRoute[1][0], kRoute[1][1], kRoute[1][2], kRoute[1][3], 0.5f);
        const float heading = std::atan2(b.x - a.x, -(b.y - a.y)) / kDegToRad;
        const lv_point_t tip = off(c, int32_t(b.x), int32_t(b.y));
        p.triangle(polar(tip, heading, 12), polar(tip, heading + 140, 10), polar(tip, heading - 140, 10), tint(accent));

        // Start, waypoint, goal.
        p.disc(off(c, -72, 76), 6, kConeBg, LV_OPA_COVER, 2, kDim);
        p.disc(off(c, -2, 8), 5, kConeBg, LV_OPA_COVER, 2, accent);
        p.disc(off(c, 60, -56), 9, kConeBg, LV_OPA_COVER, 2, palette().title);
        p.disc(off(c, 60, -56), 3, palette().title);
    };
}

// ---- radar ----

CardPreview radar(comms::Robot& robot, const lv_image_dsc_t* body, int anchor_x, int anchor_y) {
    return {[&robot, body, anchor_x, anchor_y](const Painter& p, lv_point_t c, lv_color_t accent) {
        constexpr float kAngles[5] = {0, -45, 45, -90, 90};  // F, FL, FR, L, R
        constexpr float kPlaceholder[5] = {0.82f, 0.48f, 1.0f, 0.36f, 0.7f};
        constexpr float kLen = 100, kHalf = 13.5f, kMaxMm = 1300;
        const comms::Telemetry& t = robot.telemetry();
        const lv_point_t o = off(c, 0, -8);
        const lv_color_t bg = mix(kConeBg, accent, 0.12f);
        for (int i = 0; i < 5; ++i) {
            p.wedge(o, kAngles[i], kHalf, kLen, bg);
            const float f = t.has_ranges ? std::fmin(t.ranges[i], kMaxMm) / kMaxMm : kPlaceholder[i];
            const float len = std::fmax(6.0f, kLen * f);
            p.wedge(o, kAngles[i], kHalf, len, t.has_ranges ? mix(bg, accent, 0.4f) : kConeBgEdge);
            p.arc(o, int32_t(len), 3, kAngles[i] - kHalf, kAngles[i] + kHalf, t.has_ranges ? tint(accent) : kTickMinor);
        }
        if (body) {
            // Scale the body to about half size, its front at the cones' origin.
            constexpr int32_t kScale = 120;
            const int32_t w = int32_t(body->header.w), h = int32_t(body->header.h);
            const lv_point_t at = off(o, (w / 2 - anchor_x) * kScale / 256, (h / 2 - anchor_y) * kScale / 256);
            // Scaled once into a sprite: LVGL's scaled-image path costs
            // several ms on every frame of a swipe.
            const int32_t sw = w * kScale / 256 + 2, sh = h * kScale / 256 + 2;
            char key[40];
            std::snprintf(key, sizeof(key), "body %p @%d", static_cast<const void*>(body), int(kScale));
            const lv_image_dsc_t* small = sprites::cached(key, sw, sh, [&](const Painter& q) {
                q.image(body, {sw / 2, sh / 2}, kScale);
            });
            if (small) {
                p.image(small, at);
            } else {
                p.image(body, at, kScale);
            }
        } else {
            p.disc(o, 6, accent);
        }
    }, [&robot] { return robot.packets(); }};
}

// ---- servo ring ----

namespace {
lv_color_t temp_color(float c) {
    const Palette& pal = palette();
    if (c >= 60) return pal.alert;
    if (c >= 50) return pal.warning;
    return pal.good;
}
}  // namespace

CardPreview servo_ring(comms::Robot& robot, int count) {
    return {[&robot, count](const Painter& p, lv_point_t c, lv_color_t) {
        const comms::Telemetry& t = robot.telemetry();
        const float step = 360.0f / count;
        for (int i = 0; i < count; ++i) {
            const float a = i * step;
            const bool hot = t.has_hottest && t.hottest_id == i + 1;
            p.arc(c, 106, 16, a - step * 0.42f, a + step * 0.42f, hot ? temp_color(t.hottest_c) : palette().scroll,
                  hot ? LV_OPA_COVER : LV_OPA_50);
        }
        char buf[8];
        std::snprintf(buf, sizeof(buf), "%d", count);
        p.text(off(c, 0, -10), buf, &lv_font_montserrat_48, kText);
        p.text(off(c, 0, 30), "servos", &lv_font_montserrat_14, kDim);
    }, [&robot] { return robot.packets(); }};
}

// ---- PID step response ----

CardPreview response() {
    return [](const Painter& p, lv_point_t c, lv_color_t accent) {
        constexpr int32_t kX0 = -84, kX1 = 84, kBase = 44, kUnit = 72;
        p.line(off(c, kX0, kBase), off(c, kX1, kBase), kConeBgEdge, 2);
        p.line(off(c, kX0, kBase), off(c, kX0, kBase - 96), kConeBgEdge, 2);
        for (int32_t x = kX0; x < kX1; x += 12) p.line(off(c, x, kBase - kUnit), off(c, x + 5, kBase - kUnit), kTickMinor, 2);
        std::vector<lv_point_t> pts = {off(c, kX0, kBase)};
        for (int i = 1; i <= 48; ++i) {
            const float s = 1.6f * i / 48;
            const float v = 1 - std::exp(-3 * s) * (std::cos(8 * s) + 0.375f * std::sin(8 * s));
            pts.push_back(off(c, kX0 + (kX1 - kX0) * i / 48, kBase - int32_t(std::lround(v * kUnit))));
        }
        p.polyline(pts, accent, 3);
    };
}

// ---- motor gauge ----

CardPreview gauge() {
    return [](const Painter& p, lv_point_t c, lv_color_t accent) {
        constexpr float kA0 = -135, kA1 = 135, kNeedle = -20;
        p.arc(c, 88, 10, kA0, kA1, kConeBgEdge, LV_OPA_COVER, true);
        p.arc(c, 88, 10, kA0, kNeedle, accent, LV_OPA_COVER, true);
        for (float a = kA0; a <= kA1 + 0.1f; a += 27) p.line(polar(c, a, 64), polar(c, a, 72), kTickMinor, 2);
        p.line(c, polar(c, kNeedle, 66), tint(accent), 4);
        p.disc(c, 9, accent);
    };
}

// ---- status lines ----

CardStatusFn link_status(comms::Robot& robot) {
    return [&robot](lv_color_t accent) -> CardStatus {
        if (!robot.configured()) return {"no MAC set in secrets.h", palette().alert};
        const int64_t since = robot.ms_since_heard();
        if (since < 0) return {"not heard yet", kDim};
        char buf[48];
        if (since <= kOnlineMs) {
            const comms::Telemetry& t = robot.telemetry();
            if (t.has_volts) {
                std::snprintf(buf, sizeof(buf), "online%s%.1f V", kBullet, t.volts);
            } else {
                std::snprintf(buf, sizeof(buf), "online%s%d dBm", kBullet, robot.rssi());
            }
            return {buf, tint(accent)};
        }
        const int64_t s = since / 1000;
        if (s < 120) {
            std::snprintf(buf, sizeof(buf), "last heard %d s ago", int(s));
        } else {
            std::snprintf(buf, sizeof(buf), "last heard %d min ago", int(s / 60));
        }
        return {buf, kDim};
    };
}

CardStatusFn missions_status(ChainPtr missions) {
    return [missions](lv_color_t accent) -> CardStatus {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%u missions%s%s", unsigned(missions->size()), kBullet,
                      missions->current().name().c_str());
        return {buf, tint(accent)};
    };
}

CardStatusFn hottest_status(comms::Robot& robot) {
    return [&robot](lv_color_t) -> CardStatus {
        const comms::Telemetry& t = robot.telemetry();
        if (!t.has_hottest) return {"not ported yet", kDim};
        char buf[48];
        std::snprintf(buf, sizeof(buf), "hottest %.0f%sC%sservo %d", t.hottest_c, kDeg, kBullet, t.hottest_id);
        return {buf, temp_color(t.hottest_c)};
    };
}

CardStatusFn todo_status() {
    return [](lv_color_t) -> CardStatus { return {"not ported yet", kDim}; };
}

}  // namespace ui::cards
