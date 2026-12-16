#include "board/cst820.h"

#include <utility>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace board {

namespace {
constexpr const char* TAG = "cst820";
}

esp_err_t Cst820::init(I2cBus& bus, Tca9554& io, uint16_t width, uint16_t height, Orientation o) {
    w_ = width;
    h_ = height;
    o_ = o;

    io.set(pins::Exio::TouchReset, false);
    vTaskDelay(pdMS_TO_TICKS(10));
    io.set(pins::Exio::TouchReset, true);
    vTaskDelay(pdMS_TO_TICKS(50));

    esp_err_t err = dev_.init(bus, pins::ADDR_CST820);
    if (err != ESP_OK) return err;

    // Keep the controller awake so polling never NACKs (CST816 family sleeps
    // after a few idle seconds otherwise). Revisit when doing power management.
    dev_.write_reg(DIS_AUTO_SLEEP, 0x01);

    if (dev_.read_reg(CHIP_ID, &chip_id_, 1) != ESP_OK) {
        ESP_LOGW(TAG, "chip id read failed");
    } else {
        ESP_LOGI(TAG, "chip id 0x%02X", chip_id_);
    }
    return ESP_OK;
}

Cst820::Point Cst820::read() {
    // FINGER_NUM, XH, XL, YH, YL
    uint8_t buf[5];
    Point p;
    if (dev_.read_reg(FINGER_NUM, buf, sizeof(buf)) != ESP_OK) return p;
    if ((buf[0] & 0x0F) == 0) return p;

    uint16_t x = ((buf[1] & 0x0F) << 8) | buf[2];
    uint16_t y = ((buf[3] & 0x0F) << 8) | buf[4];
    if (o_.swap_xy) std::swap(x, y);
    if (o_.mirror_x) x = (w_ - 1) - x;
    if (o_.mirror_y) y = (h_ - 1) - y;
    if (x >= w_) x = w_ - 1;
    if (y >= h_) y = h_ - 1;

    p.pressed = true;
    p.x = x;
    p.y = y;
    return p;
}

}  // namespace board
