#pragma once

#include <cstdint>

#include "esp_err.h"

namespace board {

// PWM backlight on GPIO6 (LEDC, 13-bit, 5 kHz).
class Backlight {
public:
    esp_err_t init(uint8_t percent);
    void set(uint8_t percent);  // 0..100
    uint8_t get() const { return percent_; }

private:
    uint8_t percent_ = 0;
};

}  // namespace board
