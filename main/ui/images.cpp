#include "ui/images.h"

#include <cstring>
#include <map>
#include <mutex>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "jpeg_decoder.h"

// Symbols created by EMBED_FILES in main/CMakeLists.txt.
#define EMBEDDED(sym)                                              \
    extern const uint8_t sym##_start[] asm("_binary_" #sym "_start"); \
    extern const uint8_t sym##_end[] asm("_binary_" #sym "_end")
EMBEDDED(crawler_jpg);
EMBEDDED(pendu_jpg);
EMBEDDED(roz_jpg);
EMBEDDED(ttrobot_jpg);

namespace ui::images {

namespace {

constexpr const char* TAG = "images";

std::mutex s_mutex;
std::map<const Jpeg*, lv_image_dsc_t*> s_cache;

lv_image_dsc_t* decode(const Jpeg& j) {
    const int64_t t0 = esp_timer_get_time();

    esp_jpeg_image_cfg_t cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.indata = const_cast<uint8_t*>(j.start);
    cfg.indata_size = static_cast<uint32_t>(j.end - j.start);
    cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
    cfg.out_scale = JPEG_IMAGE_SCALE_0;
    cfg.flags.swap_color_bytes = 0;  // little-endian RGB565 == LVGL's native order

    esp_jpeg_image_output_t info;
    if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK) {
        ESP_LOGE(TAG, "%s: not a decodable JPEG", j.name);
        return nullptr;
    }
    const size_t bytes = size_t(info.width) * info.height * 2;
    auto* pixels = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
    auto* dsc = static_cast<lv_image_dsc_t*>(heap_caps_calloc(1, sizeof(lv_image_dsc_t), MALLOC_CAP_DEFAULT));
    if (!pixels || !dsc) {
        ESP_LOGE(TAG, "%s: out of memory (%u bytes)", j.name, unsigned(bytes));
        heap_caps_free(pixels);
        heap_caps_free(dsc);
        return nullptr;
    }
    cfg.outbuf = pixels;
    cfg.outbuf_size = bytes;
    if (esp_jpeg_decode(&cfg, &info) != ESP_OK) {
        ESP_LOGE(TAG, "%s: decode failed", j.name);
        heap_caps_free(pixels);
        heap_caps_free(dsc);
        return nullptr;
    }

    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc->header.cf = LV_COLOR_FORMAT_RGB565;
    dsc->header.w = info.width;
    dsc->header.h = info.height;
    dsc->header.stride = info.width * 2;
    dsc->data_size = bytes;
    dsc->data = pixels;

    ESP_LOGI(TAG, "%s: %ux%u decoded in %lld ms", j.name, info.width, info.height,
             (esp_timer_get_time() - t0) / 1000);
    return dsc;
}

}  // namespace

const Jpeg& crawler() {
    static const Jpeg j{"crawler", crawler_jpg_start, crawler_jpg_end};
    return j;
}
const Jpeg& pendu() {
    static const Jpeg j{"pendu", pendu_jpg_start, pendu_jpg_end};
    return j;
}
const Jpeg& roz() {
    static const Jpeg j{"roz", roz_jpg_start, roz_jpg_end};
    return j;
}
const Jpeg& ttrobot() {
    static const Jpeg j{"ttrobot", ttrobot_jpg_start, ttrobot_jpg_end};
    return j;
}

const lv_image_dsc_t* get(const Jpeg& jpeg) {
    std::lock_guard<std::mutex> lock(s_mutex);
    auto it = s_cache.find(&jpeg);
    if (it != s_cache.end()) return it->second;
    lv_image_dsc_t* dsc = decode(jpeg);
    s_cache[&jpeg] = dsc;  // cache failures too, so we don't retry every build
    return dsc;
}

void preload() {
    for (const Jpeg* j : {&crawler(), &pendu(), &roz(), &ttrobot()}) get(*j);
}

}  // namespace ui::images
