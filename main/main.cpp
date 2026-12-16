// URC-LARGE — Universal Robot Controller on the Waveshare ESP32-S3-Touch-LCD-2.1.

#include <memory>

#include "board/board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "storage.h"
#include "lvgl_port.h"
#include "ui/images.h"
#include "ui/nav/navigator.h"
#include "ui/screens/admin_window.h"
#include "ui/screens/diagnostics_window.h"
#include "ui/screens/robot_windows.h"
#include "ui/screens/theme_window.h"
#include "ui/theme.h"

namespace {

constexpr const char* TAG = "urc";
constexpr uint8_t kDefaultBrightness = 70;

// Window tree, same shape as the MicroPython URC:
//   level 0  [ADMIN, THEMES, DIAGNOSTICS]         (old: [Admin, Theme])
//   level 1  [CRAWLER, PENDU, ROZ, TTROBOT]       pushed by tapping the ADMIN title
//   level 2  Choose menu                          pushed by tapping a robot
void build_ui(board::Board& b) {
    using ui::RobotWindow;
    auto robots = std::make_shared<ui::WindowChain>(
        "robots", std::vector<ui::WindowPtr>{
                      std::make_shared<RobotWindow>("CRAWLER", &ui::images::crawler(), lv_color_make(255, 152, 0),
                                                    std::vector<std::string>{"MISSION", "SENSORS", "MOTORS"}),
                      std::make_shared<RobotWindow>("PENDU", &ui::images::pendu(), lv_color_make(156, 39, 176),
                                                    std::vector<std::string>{"MISSION", "SENSORS", "PID"}),
                      std::make_shared<RobotWindow>("ROZ", &ui::images::roz(), lv_color_make(33, 150, 243),
                                                    std::vector<std::string>{"MISSION", "SENSORS", "SERVOS"}),
                      std::make_shared<RobotWindow>("TTROBOT", &ui::images::ttrobot(), lv_color_make(76, 175, 80),
                                                    std::vector<std::string>{}),
                  });

    auto admin = std::make_shared<ui::WindowChain>(
        "admin", std::vector<ui::WindowPtr>{
                     std::make_shared<ui::AdminWindow>(b, robots),
                     std::make_shared<ui::ThemeWindow>(),
                     std::make_shared<ui::DiagnosticsWindow>(b),
                 });

    auto& nav = ui::Navigator::get();
    nav.init(b.backlight);
    nav.push(admin);
}

void init_nvs() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition reformatted");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

}  // namespace

extern "C" void app_main() {
    ESP_LOGI(TAG, "URC-LARGE starting");
    init_nvs();
    if (storage::mount() != ESP_OK) ESP_LOGW(TAG, "no storage: built-in theme only");

    auto& b = board::get();
    ESP_ERROR_CHECK(b.init());
    ESP_ERROR_CHECK(gfx::start(b));

    {
        gfx::Lock lock;
        ui::load_themes(storage::kBasePath);
        build_ui(b);
    }

    // Let the first frames render before lighting the panel (hides power-on noise).
    vTaskDelay(pdMS_TO_TICKS(150));
    b.backlight.set(kDefaultBrightness);

    // Decode the robot photos now (outside the LVGL lock) so the robot chain
    // opens without a stall.
    ui::images::preload();

    ESP_LOGI(TAG, "up");
}
