#include "board/tca9554.h"

namespace board {

esp_err_t Tca9554::init(I2cBus& bus, uint8_t addr, uint8_t direction_inputs, uint8_t initial_outputs) {
    lock_ = xSemaphoreCreateMutex();
    if (!lock_) return ESP_ERR_NO_MEM;
    esp_err_t err = dev_.init(bus, addr);
    if (err != ESP_OK) return err;
    out_ = initial_outputs;
    if ((err = dev_.write_reg(OUTPUT, out_)) != ESP_OK) return err;
    if ((err = dev_.write_reg(POLARITY, 0x00)) != ESP_OK) return err;
    return dev_.write_reg(CONFIG, direction_inputs);
}

esp_err_t Tca9554::set(pins::Exio pin, bool level) {
    const uint8_t mask = 1u << static_cast<uint8_t>(pin);
    xSemaphoreTake(lock_, portMAX_DELAY);
    const uint8_t next = level ? (out_ | mask) : (out_ & ~mask);
    esp_err_t err = ESP_OK;
    if (next != out_) {
        err = dev_.write_reg(OUTPUT, next);
        if (err == ESP_OK) out_ = next;
    }
    xSemaphoreGive(lock_);
    return err;
}

bool Tca9554::get_output(pins::Exio pin) const {
    return out_ & (1u << static_cast<uint8_t>(pin));
}

esp_err_t Tca9554::read_inputs(uint8_t& value) {
    return dev_.read_reg(INPUT, &value, 1);
}

bool Tca9554::get_input(pins::Exio pin) {
    uint8_t v = 0;
    if (read_inputs(v) != ESP_OK) return false;
    return v & (1u << static_cast<uint8_t>(pin));
}

}  // namespace board
