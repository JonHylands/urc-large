#include "board/backlight.h"

#include <cstring>

#include "board/pins.h"
#include "driver/ledc.h"

namespace board {

namespace {
constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_channel_t kChannel = LEDC_CHANNEL_0;
constexpr ledc_timer_t kTimer = LEDC_TIMER_0;
constexpr ledc_timer_bit_t kRes = LEDC_TIMER_13_BIT;
constexpr uint32_t kMaxDuty = (1u << 13) - 1;
}  // namespace

esp_err_t Backlight::init(uint8_t percent) {
    ledc_timer_config_t t;
    std::memset(&t, 0, sizeof(t));
    t.speed_mode = kMode;
    t.duty_resolution = kRes;
    t.timer_num = kTimer;
    t.freq_hz = 5000;
    t.clk_cfg = LEDC_AUTO_CLK;
    esp_err_t err = ledc_timer_config(&t);
    if (err != ESP_OK) return err;

    ledc_channel_config_t c;
    std::memset(&c, 0, sizeof(c));
    c.gpio_num = pins::LCD_BACKLIGHT;
    c.speed_mode = kMode;
    c.channel = kChannel;
    c.timer_sel = kTimer;
    c.duty = 0;
    err = ledc_channel_config(&c);
    if (err != ESP_OK) return err;

    set(percent);
    return ESP_OK;
}

void Backlight::set(uint8_t percent) {
    if (percent > 100) percent = 100;
    percent_ = percent;
    // Quadratic curve: perceived brightness is far from linear in duty.
    const uint32_t duty = (kMaxDuty * percent * percent) / (100 * 100);
    ledc_set_duty(kMode, kChannel, duty);
    ledc_update_duty(kMode, kChannel);
}

}  // namespace board
