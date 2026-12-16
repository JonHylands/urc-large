// Board support for the Waveshare ESP32-S3-Touch-LCD-2.1.
// Owns every on-board peripheral; app code talks to board::get().
#pragma once

#include "board/backlight.h"
#include "board/battery.h"
#include "board/cst820.h"
#include "board/i2c_bus.h"
#include "board/pins.h"
#include "board/st7701.h"
#include "board/tca9554.h"

namespace board {

class Board {
public:
    // Brings up I2C, expander, LCD (backlight off), touch, battery ADC.
    esp_err_t init();

    void buzzer(bool on) { expander.set(pins::Exio::Buzzer, on); }

    I2cBus i2c;
    Tca9554 expander;
    St7701 lcd;
    Cst820 touch;
    Backlight backlight;
    Battery battery;
};

Board& get();

}  // namespace board
