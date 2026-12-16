#pragma once

#include <cstdint>

#include "board/i2c_bus.h"
#include "board/pins.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace board {

// TCA9554 8-bit IO expander. Output state is cached so set() is one write.
class Tca9554 {
public:
    // direction_inputs: bit=1 → input. initial_outputs applied before
    // switching pins to output so nothing glitches.
    esp_err_t init(I2cBus& bus, uint8_t addr, uint8_t direction_inputs, uint8_t initial_outputs);

    esp_err_t set(pins::Exio pin, bool level);
    bool get_output(pins::Exio pin) const;
    // Reads the input register (all 8 pins).
    esp_err_t read_inputs(uint8_t& value);
    bool get_input(pins::Exio pin);

private:
    enum Reg : uint8_t { INPUT = 0x00, OUTPUT = 0x01, POLARITY = 0x02, CONFIG = 0x03 };
    I2cDevice dev_;
    uint8_t out_ = 0;
    SemaphoreHandle_t lock_ = nullptr;
};

}  // namespace board
