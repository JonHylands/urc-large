// URC-LARGE — Universal Robot Controller on the Waveshare ESP32-S3-Touch-LCD-2.1.

#include "board/board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl_port.h"
#include "ui/bringup_screen.h"

namespace {
constexpr const char* TAG = "urc";
constexpr uint8_t kDefaultBrightness = 70;
}  // namespace

extern "C" void app_main() {
    ESP_LOGI(TAG, "URC-LARGE starting");

    auto& b = board::get();
    ESP_ERROR_CHECK(b.init());
    ESP_ERROR_CHECK(gfx::start(b));

    {
        gfx::Lock lock;
        ui::show_bringup_screen(b, kDefaultBrightness);
    }

    // Let the first frames render before lighting the panel (hides power-on noise).
    vTaskDelay(pdMS_TO_TICKS(150));
    b.backlight.set(kDefaultBrightness);

    ESP_LOGI(TAG, "up");
}
