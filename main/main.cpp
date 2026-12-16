// URC-LARGE — Universal Robot Controller on the Waveshare ESP32-S3-Touch-LCD-2.1.

#include <memory>

#include "board/board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl_port.h"
#include "ui/images.h"
#include "ui/nav/navigator.h"
#include "ui/screens/admin_window.h"
#include "ui/screens/diagnostics_window.h"
#include "ui/screens/robot_windows.h"

namespace {

constexpr const char* TAG = "urc";
constexpr uint8_t kDefaultBrightness = 70;

// Window tree, same shape as the MicroPython URC:
//   level 0  [ADMIN, DIAGNOSTICS]                 (old: [Admin, Theme])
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
                     std::make_shared<ui::DiagnosticsWindow>(b),
                 });

    auto& nav = ui::Navigator::get();
    nav.init(b.backlight);
    nav.push(admin);
}

}  // namespace

extern "C" void app_main() {
    ESP_LOGI(TAG, "URC-LARGE starting");

    auto& b = board::get();
    ESP_ERROR_CHECK(b.init());
    ESP_ERROR_CHECK(gfx::start(b));

    {
        gfx::Lock lock;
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
