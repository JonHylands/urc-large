#include "lvgl_port.h"

#include <cstdint>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"

namespace gfx {

namespace {

constexpr const char* TAG = "lvgl";
constexpr int kTaskCore = 1;
constexpr int kTaskPriority = 4;
constexpr uint32_t kTaskStack = 12 * 1024;
constexpr uint32_t kMinDelayMs = 2;
constexpr uint32_t kMaxDelayMs = 33;

SemaphoreHandle_t s_mutex = nullptr;
TaskHandle_t s_task = nullptr;
esp_lcd_panel_handle_t s_panel = nullptr;
board::Cst820* s_touch = nullptr;
InputFilter s_filter;
const uint16_t* s_last_frame = nullptr;

struct Injected {
    bool active = false;
    bool pressed = false;
    int32_t x = 0, y = 0;
};
Injected s_inject;  // written under the Lock, read in the LVGL task

// ISR: end of a scanned-out frame. Wakes the LVGL task waiting in flush.
IRAM_ATTR bool on_frame_done(void*) {
    BaseType_t woken = pdFALSE;
    if (s_task) vTaskNotifyGiveFromISR(s_task, &woken);
    return woken == pdTRUE;
}

void flush_cb(lv_display_t* disp, const lv_area_t*, uint8_t* px_map) {
    if (lv_display_flush_is_last(disp)) {
        // px_map is one of the panel's own frame buffers: this just points the
        // RGB peripheral at it (plus a cache write-back). Then wait until the
        // previous buffer has finished scanning out before LVGL reuses it.
        ulTaskNotifyValueClear(nullptr, UINT32_MAX);
        esp_lcd_panel_draw_bitmap(s_panel, 0, 0, board::St7701::WIDTH, board::St7701::HEIGHT, px_map);
        s_last_frame = reinterpret_cast<const uint16_t*>(px_map);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
    }
    lv_display_flush_ready(disp);
}

void touch_read_cb(lv_indev_t* indev, lv_indev_data_t* data) {
    static lv_point_t last = {0, 0};
    auto p = s_touch->read();
    if (s_inject.active) {
        p.pressed = s_inject.pressed;
        p.x = static_cast<uint16_t>(s_inject.x);
        p.y = static_cast<uint16_t>(s_inject.y);
    }
    if (p.pressed) {
        last.x = p.x;
        last.y = p.y;
    }
    bool pressed = p.pressed;
    if (s_filter) pressed = s_filter(indev, pressed, last);
    data->point = last;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

uint32_t tick_cb() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void lvgl_task(void*) {
    s_task = xTaskGetCurrentTaskHandle();
    ESP_LOGI(TAG, "task running on core %d", xPortGetCoreID());
    for (;;) {
        uint32_t wait;
        {
            Lock lock;
            wait = lv_timer_handler();
        }
        if (wait < kMinDelayMs) wait = kMinDelayMs;
        if (wait > kMaxDelayMs) wait = kMaxDelayMs;
        vTaskDelay(pdMS_TO_TICKS(wait));
    }
}

}  // namespace

void set_input_filter(InputFilter filter) {
    Lock lock;
    s_filter = std::move(filter);
}

void inject_touch(bool pressed, int32_t x, int32_t y) {
    Lock lock;
    s_inject = {true, pressed, x, y};
}

void stop_injecting() {
    Lock lock;
    s_inject = {};
}

const uint16_t* last_frame() { return s_last_frame; }

Lock::Lock() { xSemaphoreTakeRecursive(s_mutex, portMAX_DELAY); }
Lock::~Lock() { xSemaphoreGiveRecursive(s_mutex); }

esp_err_t start(board::Board& b) {
    s_mutex = xSemaphoreCreateRecursiveMutex();
    if (!s_mutex) return ESP_ERR_NO_MEM;
    s_panel = b.lcd.panel();
    s_touch = &b.touch;

    lv_init();
    lv_tick_set_cb(tick_cb);

    constexpr int W = board::St7701::WIDTH, H = board::St7701::HEIGHT;
    lv_display_t* disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    // DIRECT mode: LVGL renders straight into the frame buffers and keeps the
    // two in sync itself, so only dirty areas are redrawn each frame.
    lv_display_set_buffers(disp, b.lcd.frame_buffer(0), b.lcd.frame_buffer(1), W * H * sizeof(uint16_t),
                           LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, flush_cb);

    lv_indev_t* indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_read_cb);
    lv_indev_set_display(indev, disp);

    b.lcd.set_frame_done_callback(on_frame_done, nullptr);

    BaseType_t ok = xTaskCreatePinnedToCore(lvgl_task, "lvgl", kTaskStack, nullptr, kTaskPriority, nullptr, kTaskCore);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

}  // namespace gfx
