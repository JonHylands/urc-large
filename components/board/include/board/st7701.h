#pragma once

#include <cstdint>

#include "board/tca9554.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"

namespace board {

// ST7701S 480x480 round IPS panel. Configured once over a bit-banged 3-wire
// (9-bit) SPI link, then driven by the ESP32-S3 RGB peripheral from two PSRAM
// frame buffers.
class St7701 {
public:
    static constexpr int WIDTH = 480;
    static constexpr int HEIGHT = 480;
    static constexpr int NUM_FBS = 2;

    using FrameDoneCb = bool (*)(void* ctx);  // called from ISR; return true to yield

    esp_err_t init(Tca9554& expander);

    esp_lcd_panel_handle_t panel() const { return panel_; }
    void* frame_buffer(int i) const { return fb_[i]; }

    // Fires once per completed frame (end of bounce-buffer frame / vsync).
    void set_frame_done_callback(FrameDoneCb cb, void* ctx) {
        frame_done_ctx_ = ctx;
        frame_done_cb_ = cb;
    }

private:
    void spi_write9(bool is_data, uint8_t byte);
    void send_init_sequence();
    esp_err_t create_rgb_panel();
    static bool on_frame_done(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t*, void* user);

    esp_lcd_panel_handle_t panel_ = nullptr;
    void* fb_[NUM_FBS] = {};
    FrameDoneCb frame_done_cb_ = nullptr;
    void* frame_done_ctx_ = nullptr;
};

}  // namespace board
