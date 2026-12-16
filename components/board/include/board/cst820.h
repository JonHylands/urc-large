#pragma once

#include <cstdint>

#include "board/i2c_bus.h"
#include "board/tca9554.h"

namespace board {

struct TouchOrientation {
    bool swap_xy = false;
    bool mirror_x = false;
    bool mirror_y = false;
};

// CST820 single-point capacitive touch (CST816-family register map).
class Cst820 {
public:
    struct Point {
        bool pressed = false;
        uint16_t x = 0;
        uint16_t y = 0;
    };

    using Orientation = TouchOrientation;

    esp_err_t init(I2cBus& bus, Tca9554& io, uint16_t width, uint16_t height, Orientation o = {});
    // Polls the controller. On I2C error, reports "not pressed".
    Point read();
    uint8_t chip_id() const { return chip_id_; }

private:
    enum Reg : uint8_t {
        GESTURE = 0x01,
        FINGER_NUM = 0x02,
        XPOS_H = 0x03,
        CHIP_ID = 0xA7,
        DIS_AUTO_SLEEP = 0xFE,
    };

    I2cDevice dev_;
    uint16_t w_ = 0, h_ = 0;
    Orientation o_;
    uint8_t chip_id_ = 0;
};

}  // namespace board
