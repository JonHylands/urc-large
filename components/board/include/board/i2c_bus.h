#pragma once

#include <cstddef>
#include <cstdint>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"

namespace board {

// Thin wrapper over the IDF i2c_master driver. The driver serialises access
// per bus, so devices on different tasks can share one I2cBus safely.
class I2cBus {
public:
    esp_err_t init(gpio_num_t sda, gpio_num_t scl, uint32_t hz);
    i2c_master_bus_handle_t handle() const { return bus_; }
    bool probe(uint8_t addr) const;
    uint32_t speed_hz() const { return hz_; }

private:
    i2c_master_bus_handle_t bus_ = nullptr;
    uint32_t hz_ = 0;
};

// One 7-bit device on an I2cBus with 8-bit register addressing.
class I2cDevice {
public:
    esp_err_t init(I2cBus& bus, uint8_t addr);
    esp_err_t write_reg(uint8_t reg, uint8_t value);
    esp_err_t write_reg(uint8_t reg, const uint8_t* data, size_t len);
    esp_err_t read_reg(uint8_t reg, uint8_t* data, size_t len);

private:
    i2c_master_dev_handle_t dev_ = nullptr;
};

}  // namespace board
