#include "board/board.h"

#include <initializer_list>

#include "esp_check.h"
#include "esp_log.h"

namespace board {

namespace {
constexpr const char* TAG = "board";

constexpr uint8_t bit(pins::Exio e) { return 1u << static_cast<uint8_t>(e); }

// Interrupt lines are inputs; everything else is an output.
constexpr uint8_t kExioInputs = bit(pins::Exio::ImuInt1) | bit(pins::Exio::ImuInt2) | bit(pins::Exio::RtcInt);
// Resets released, chip selects idle high, buzzer off.
constexpr uint8_t kExioInitial =
    bit(pins::Exio::LcdReset) | bit(pins::Exio::TouchReset) | bit(pins::Exio::LcdCs) | bit(pins::Exio::SdCs);
}  // namespace

Board& get() {
    static Board b;
    return b;
}

esp_err_t Board::init() {
    ESP_RETURN_ON_ERROR(i2c.init(pins::I2C_SDA, pins::I2C_SCL, pins::I2C_HZ), TAG, "i2c");

    for (uint8_t addr : {pins::ADDR_CST820, pins::ADDR_TCA9554, pins::ADDR_PCF85063, pins::ADDR_QMI8658}) {
        ESP_LOGI(TAG, "i2c 0x%02X: %s", addr, i2c.probe(addr) ? "present" : "MISSING");
    }

    ESP_RETURN_ON_ERROR(expander.init(i2c, pins::ADDR_TCA9554, kExioInputs, kExioInitial), TAG, "tca9554");
    ESP_RETURN_ON_ERROR(backlight.init(0), TAG, "backlight");
    ESP_RETURN_ON_ERROR(lcd.init(expander), TAG, "st7701");
    ESP_RETURN_ON_ERROR(touch.init(i2c, expander, St7701::WIDTH, St7701::HEIGHT), TAG, "cst820");
    if (battery.init() != ESP_OK) ESP_LOGW(TAG, "battery ADC init failed");

    ESP_LOGI(TAG, "board ready");
    return ESP_OK;
}

}  // namespace board
