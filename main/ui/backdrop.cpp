#include "ui/backdrop.h"

#include <cmath>
#include <cstdint>
#include <vector>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "ui/theme.h"

namespace ui::backdrop {

namespace {

constexpr const char* TAG = "backdrop";
constexpr int kSize = 480;
// The gradient is vertical, so a narrow strip tiled across the screen is
// enough. Its width is a multiple of the dither pattern's 8, so the tiles
// join seamlessly, and it's small enough to stay mostly in cache: a full
// 480 x 480 image cost ~23 ms more per full-screen frame than a flat fill.
constexpr int kStripW = 32;

// The gradient, from the design canvas. Dark themes: the top is the
// background lifted to a slate (#101A1F over black) with 14% of the accent
// mixed in; 58% of the way down it is the background plus #070C0F, and at
// the bottom the background itself. Light themes: the background with 8% of
// the accent at the top, darkening by 10% toward the bottom.
constexpr float kAccentMix = 0.14f;
constexpr float kTopLift[3] = {0x10, 0x1A, 0x1F};
constexpr float kMidLift[3] = {0x07, 0x0C, 0x0F};
constexpr float kMidAt = 0.58f;
constexpr float kLightAccentMix = 0.08f;
constexpr float kLightDarken = 0.10f;
// Each stop's distance from the background is scaled by this: on the board
// the canvas's gradient looked too faint, so it is doubled.
constexpr float kStrength = 2.0f;

// 8x8 Bayer matrix: thresholds 0..63.
constexpr uint8_t kBayer[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38},
    {60, 28, 52, 20, 62, 30, 54, 22}, {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37},  {63, 31, 55, 23, 61, 29, 53, 21},
};

struct Entry {
    uint32_t key;
    lv_image_dsc_t* dsc;
};
std::vector<Entry> s_cache;

// v (0..255) to `levels` steps (31 or 63), dithered by threshold t (0..1).
inline uint16_t quantize(float v, float levels, float t) {
    const int q = int(v * levels / 255.0f + t);
    return uint16_t(q < 0 ? 0 : q > int(levels) ? int(levels) : q);
}

lv_image_dsc_t* render(lv_color_t accent) {
    const int64_t t0 = esp_timer_get_time();
    const size_t bytes = size_t(kStripW) * kSize * 2;
    auto* px = static_cast<uint16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
    auto* dsc = static_cast<lv_image_dsc_t*>(heap_caps_calloc(1, sizeof(lv_image_dsc_t), MALLOC_CAP_DEFAULT));
    if (!px || !dsc) {
        ESP_LOGE(TAG, "out of memory (%u bytes)", unsigned(bytes));
        heap_caps_free(px);
        heap_caps_free(dsc);
        return nullptr;
    }

    const lv_color_t b = palette().background;
    const float bg[3] = {float(b.red), float(b.green), float(b.blue)};
    const float acc[3] = {float(accent.red), float(accent.green), float(accent.blue)};
    const bool dark = current_theme().dark;
    float top[3], mid[3], bottom[3];
    for (int c = 0; c < 3; ++c) {
        if (dark) {
            const float lifted = std::fmin(255.0f, bg[c] + kTopLift[c]);
            top[c] = lifted + (acc[c] - lifted) * kAccentMix;
            mid[c] = std::fmin(255.0f, bg[c] + kMidLift[c]);
            bottom[c] = bg[c];
        } else {
            top[c] = bg[c] + (acc[c] - bg[c]) * kLightAccentMix;
            bottom[c] = bg[c] * (1.0f - kLightDarken);
            mid[c] = top[c] + (bottom[c] - top[c]) * kMidAt;
        }
        auto stretch = [&](float v) { return std::fmin(255.0f, std::fmax(0.0f, bg[c] + (v - bg[c]) * kStrength)); };
        top[c] = stretch(top[c]);
        mid[c] = stretch(mid[c]);
        bottom[c] = stretch(bottom[c]);
    }

    for (int y = 0; y < kSize; ++y) {
        const float f = float(y) / (kSize - 1);
        float rgb[3];
        for (int c = 0; c < 3; ++c) {
            rgb[c] = f < kMidAt ? top[c] + (mid[c] - top[c]) * (f / kMidAt)
                                : mid[c] + (bottom[c] - mid[c]) * ((f - kMidAt) / (1.0f - kMidAt));
        }
        uint16_t* row = px + size_t(y) * kStripW;
        const uint8_t* bayer = kBayer[y & 7];
        for (int x = 0; x < kStripW; ++x) {
            const float t = (bayer[x & 7] + 0.5f) / 64.0f;
            row[x] = uint16_t(quantize(rgb[0], 31, t) << 11 | quantize(rgb[1], 63, t) << 5 | quantize(rgb[2], 31, t));
        }
    }

    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc->header.cf = LV_COLOR_FORMAT_RGB565;
    dsc->header.w = kStripW;
    dsc->header.h = kSize;
    dsc->header.stride = kStripW * 2;
    dsc->data_size = bytes;
    dsc->data = reinterpret_cast<const uint8_t*>(px);
    ESP_LOGI(TAG, "#%02x%02x%02x rendered in %lld ms", accent.red, accent.green, accent.blue,
             (esp_timer_get_time() - t0) / 1000);
    return dsc;
}

}  // namespace

const lv_image_dsc_t* get(lv_color_t accent) {
    const uint32_t key = lv_color_to_u32(accent) & 0xFFFFFF;
    for (const Entry& e : s_cache) {
        if (e.key == key) return e.dsc;
    }
    lv_image_dsc_t* dsc = render(accent);
    s_cache.push_back({key, dsc});  // failures too, so we don't retry every build
    return dsc;
}

void apply(lv_obj_t* screen, lv_color_t accent) {
    if (const lv_image_dsc_t* img = get(accent)) {
        lv_obj_set_style_bg_image_src(screen, img, 0);
        lv_obj_set_style_bg_image_tiled(screen, true, 0);
    }
}

void clear() {
    for (const Entry& e : s_cache) {
        if (!e.dsc) continue;
        lv_image_cache_drop(e.dsc);
        heap_caps_free(const_cast<uint8_t*>(e.dsc->data));
        heap_caps_free(e.dsc);
    }
    s_cache.clear();
}

}  // namespace ui::backdrop
