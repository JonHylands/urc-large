#include "board/i2c_bus.h"

#include <cstring>

namespace board {

namespace {
constexpr int kTimeoutMs = 50;
}

esp_err_t I2cBus::init(gpio_num_t sda, gpio_num_t scl, uint32_t hz) {
    i2c_master_bus_config_t cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = sda;
    cfg.scl_io_num = scl;
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = true;
    hz_ = hz;
    return i2c_new_master_bus(&cfg, &bus_);
}

bool I2cBus::probe(uint8_t addr) const {
    return i2c_master_probe(bus_, addr, kTimeoutMs) == ESP_OK;
}

esp_err_t I2cDevice::init(I2cBus& bus, uint8_t addr) {
    i2c_device_config_t cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = addr;
    cfg.scl_speed_hz = bus.speed_hz();
    return i2c_master_bus_add_device(bus.handle(), &cfg, &dev_);
}

esp_err_t I2cDevice::write_reg(uint8_t reg, uint8_t value) {
    const uint8_t buf[2] = {reg, value};
    return i2c_master_transmit(dev_, buf, sizeof(buf), kTimeoutMs);
}

esp_err_t I2cDevice::write_reg(uint8_t reg, const uint8_t* data, size_t len) {
    uint8_t buf[33];
    if (len > sizeof(buf) - 1) return ESP_ERR_INVALID_SIZE;
    buf[0] = reg;
    std::memcpy(buf + 1, data, len);
    return i2c_master_transmit(dev_, buf, len + 1, kTimeoutMs);
}

esp_err_t I2cDevice::read_reg(uint8_t reg, uint8_t* data, size_t len) {
    return i2c_master_transmit_receive(dev_, &reg, 1, data, len, kTimeoutMs);
}

}  // namespace board
