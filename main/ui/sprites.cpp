#include "ui/sprites.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "esp_heap_caps.h"
#include "esp_log.h"

namespace ui::sprites {

namespace {

constexpr const char* TAG = "sprites";
constexpr float kDegToRad = float(M_PI) / 180.0f;

struct Sprite {
    lv_image_dsc_t dsc;
    uint8_t* px;
};

// Whether `a` lies on the arc from a0 clockwise to a1 (degrees, 0..360).
bool on_arc(float a, float a0, float a1) {
    return a0 <= a1 ? a >= a0 && a <= a1 : a >= a0 || a <= a1;
}

}  // namespace

lv_obj_t* arc(lv_obj_t* parent, lv_point_t c, int32_t r, int32_t width, int32_t a0, int32_t a1, lv_color_t color,
              lv_opa_t opa, bool rounded) {
    const float mid = float(r) - float(width) / 2;  // the band's centre line
    const float half = float(width) / 2;
    const float s0 = float(((a0 % 360) + 360) % 360), s1 = float(((a1 % 360) + 360) % 360);
    const float e0x = mid * std::cos(s0 * kDegToRad), e0y = mid * std::sin(s0 * kDegToRad);
    const float e1x = mid * std::cos(s1 * kDegToRad), e1y = mid * std::sin(s1 * kDegToRad);

    // Bounding box, relative to c: sample the centre line, pad by half the width.
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    const float span = s0 <= s1 ? s1 - s0 : s1 + 360 - s0;
    for (int i = 0; i <= 64; ++i) {
        const float a = (s0 + span * float(i) / 64) * kDegToRad;
        const float x = mid * std::cos(a), y = mid * std::sin(a);
        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    }
    const int32_t bx = int32_t(std::floor(x0 - half - 1)), by = int32_t(std::floor(y0 - half - 1));
    const int32_t w = int32_t(std::ceil(x1 + half + 1)) - bx + 1, h = int32_t(std::ceil(y1 + half + 1)) - by + 1;

    auto* s = static_cast<Sprite*>(heap_caps_calloc(1, sizeof(Sprite), MALLOC_CAP_DEFAULT));
    auto* px = s ? static_cast<uint8_t*>(heap_caps_malloc(size_t(w) * h * 4, MALLOC_CAP_SPIRAM)) : nullptr;
    if (!px) {
        ESP_LOGE(TAG, "out of memory (%dx%d)", int(w), int(h));
        heap_caps_free(s);
        return nullptr;
    }

    // Coverage of each pixel: distance from its centre to the band's centre
    // line (or, past the ends, to the end points: round caps; or nothing).
    for (int32_t y = 0; y < h; ++y) {
        uint8_t* row = px + size_t(y) * w * 4;
        for (int32_t x = 0; x < w; ++x) {
            const float dx = float(bx + x) + 0.5f, dy = float(by + y) + 0.5f;
            const float rho = std::sqrt(dx * dx + dy * dy);
            float a = std::atan2(dy, dx) / kDegToRad;
            if (a < 0) a += 360;
            float d;
            if (on_arc(a, s0, s1)) {
                d = std::fabs(rho - mid);
            } else if (rounded) {
                d = std::min(std::hypot(dx - e0x, dy - e0y), std::hypot(dx - e1x, dy - e1y));
            } else {
                d = 1e9f;
            }
            const float cov = std::clamp(half + 0.5f - d, 0.0f, 1.0f);
            uint8_t* p = row + x * 4;  // ARGB8888 is B, G, R, A in memory
            p[0] = color.blue;
            p[1] = color.green;
            p[2] = color.red;
            p[3] = uint8_t(std::lround(cov * opa));
        }
    }

    s->px = px;
    s->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s->dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
    s->dsc.header.w = uint32_t(w);
    s->dsc.header.h = uint32_t(h);
    s->dsc.header.stride = uint32_t(w * 4);
    s->dsc.data_size = uint32_t(w * h * 4);
    s->dsc.data = px;

    lv_obj_t* img = lv_image_create(parent);
    lv_image_set_src(img, &s->dsc);
    lv_obj_set_pos(img, c.x + bx, c.y + by);
    lv_obj_set_clickable(img, false);
    lv_obj_add_event_cb(
        img,
        [](lv_event_t* e) {
            auto* sp = static_cast<Sprite*>(lv_event_get_user_data(e));
            lv_image_cache_drop(&sp->dsc);
            heap_caps_free(sp->px);
            heap_caps_free(sp);
        },
        LV_EVENT_DELETE, s);
    return img;
}

namespace {

struct Cached {
    std::string key;
    lv_image_dsc_t* dsc;
};
std::vector<Cached> s_cache;

}  // namespace

const lv_image_dsc_t* cached(const std::string& key, int32_t w, int32_t h,
                             const std::function<void(const draw::Painter&)>& paint) {
    for (const Cached& c : s_cache) {
        if (c.key == key) return c.dsc;
    }
    const size_t bytes = size_t(w) * h * 4;
    auto* px = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
    auto* dsc = static_cast<lv_image_dsc_t*>(heap_caps_calloc(1, sizeof(lv_image_dsc_t), MALLOC_CAP_DEFAULT));
    if (!px || !dsc) {
        ESP_LOGE(TAG, "%s: out of memory (%dx%d)", key.c_str(), int(w), int(h));
        heap_caps_free(px);
        heap_caps_free(dsc);
        s_cache.push_back({key, nullptr});  // don't retry on every draw
        return nullptr;
    }
    std::memset(px, 0, bytes);
    // Draw through a temporary canvas (with no OS, LVGL draws as it goes).
    lv_obj_t* canvas = lv_canvas_create(lv_layer_sys());
    lv_obj_set_hidden(canvas, true);
    lv_canvas_set_buffer(canvas, px, w, h, LV_COLOR_FORMAT_ARGB8888);
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    paint(draw::Painter{&layer, {0, 0}});
    lv_canvas_finish_layer(canvas, &layer);
    lv_obj_delete(canvas);

    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc->header.cf = LV_COLOR_FORMAT_ARGB8888;
    dsc->header.w = uint32_t(w);
    dsc->header.h = uint32_t(h);
    dsc->header.stride = uint32_t(w * 4);
    dsc->data_size = uint32_t(bytes);
    dsc->data = px;
    s_cache.push_back({key, dsc});
    return dsc;
}

void clear() {
    for (const Cached& c : s_cache) {
        if (!c.dsc) continue;
        lv_image_cache_drop(c.dsc);
        heap_caps_free(const_cast<uint8_t*>(c.dsc->data));
        heap_caps_free(c.dsc);
    }
    s_cache.clear();
}

}  // namespace ui::sprites
