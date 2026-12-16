#include "board/st7701.h"

#include <cstring>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace board {

namespace {

constexpr const char* TAG = "st7701";

// RGB timings from Waveshare's 2.1" demo.
constexpr uint32_t kPclkHz = 18 * 1000 * 1000;
constexpr int kHsyncPulse = 8, kHsyncBack = 10, kHsyncFront = 50;
constexpr int kVsyncPulse = 3, kVsyncBack = 8, kVsyncFront = 8;
// 10 lines of internal-SRAM bounce buffer between PSRAM and the LCD DMA.
constexpr int kBounceLines = 10;

struct InitCmd {
    uint8_t cmd;
    uint8_t len;
    uint8_t data[16];
    uint16_t delay_ms;
};

// Vendor init sequence for the Waveshare 2.1" panel (copied from their demo,
// ST7701S_screen_init type 1). Do not "tidy" without hardware to test on.
constexpr InitCmd kInit[] = {
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x10}, 0},  // Command2 BK0
    {0xC0, 2, {0x3B, 0x00}, 0},                     // Scan lines
    {0xC1, 2, {0x0B, 0x02}, 0},                     // VBP
    {0xC2, 2, {0x07, 0x02}, 0},
    {0xCC, 1, {0x10}, 0},
    {0xCD, 1, {0x08}, 0},                           // RGB format
    {0xB0, 16, {0x00, 0x11, 0x16, 0x0e, 0x11, 0x06, 0x05, 0x09,
                0x08, 0x21, 0x06, 0x13, 0x10, 0x29, 0x31, 0x18}, 0},  // +gamma
    {0xB1, 16, {0x00, 0x11, 0x16, 0x0e, 0x11, 0x07, 0x05, 0x09,
                0x09, 0x21, 0x05, 0x13, 0x11, 0x2a, 0x31, 0x18}, 0},  // -gamma
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x11}, 0},  // Command2 BK1
    {0xB0, 1, {0x6d}, 0},                           // VOP
    {0xB1, 1, {0x37}, 0},                           // VCOM
    {0xB2, 1, {0x81}, 0},                           // VGH
    {0xB3, 1, {0x80}, 0},
    {0xB5, 1, {0x43}, 0},                           // VGL
    {0xB7, 1, {0x85}, 0},
    {0xB8, 1, {0x20}, 0},
    {0xC1, 1, {0x78}, 0},
    {0xC2, 1, {0x78}, 0},
    {0xD0, 1, {0x88}, 0},
    {0xE0, 3, {0x00, 0x00, 0x02}, 0},
    {0xE1, 11, {0x03, 0xA0, 0x00, 0x00, 0x04, 0xA0, 0x00, 0x00, 0x00, 0x20, 0x20}, 0},
    {0xE2, 13, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 0},
    {0xE3, 4, {0x00, 0x00, 0x11, 0x00}, 0},
    {0xE4, 2, {0x22, 0x00}, 0},
    {0xE5, 16, {0x05, 0xEC, 0xA0, 0xA0, 0x07, 0xEE, 0xA0, 0xA0,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 0},
    {0xE6, 4, {0x00, 0x00, 0x11, 0x00}, 0},
    {0xE7, 2, {0x22, 0x00}, 0},
    {0xE8, 16, {0x06, 0xED, 0xA0, 0xA0, 0x08, 0xEF, 0xA0, 0xA0,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 0},
    {0xEB, 7, {0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00}, 0},
    {0xED, 16, {0xFF, 0xFF, 0xFF, 0xBA, 0x0A, 0xBF, 0x45, 0xFF,
                0xFF, 0x54, 0xFB, 0xA0, 0xAB, 0xFF, 0xFF, 0xFF}, 0},
    {0xEF, 6, {0x10, 0x0D, 0x04, 0x08, 0x3F, 0x1F}, 0},
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x13}, 0},  // Command2 BK3
    {0xEF, 1, {0x08}, 0},
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x00}, 0},  // back to Command1
    {0x36, 1, {0x00}, 0},                           // MADCTL
    {0x3A, 1, {0x66}, 0},                           // COLMOD (as in vendor code)
    {0x11, 0, {}, 480},                             // Sleep out
    {0x20, 0, {}, 120},                             // Inversion off
    {0x29, 0, {}, 0},                               // Display on
};

inline void delay_ms(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

}  // namespace

// 9-bit SPI, mode 0: D/C bit then 8 data bits, MSB first. ~1 MHz is plenty
// for a one-off init and avoids tying up an SPI host that the TF card needs.
void St7701::spi_write9(bool is_data, uint8_t byte) {
    auto clock_bit = [](bool bit) {
        gpio_set_level(pins::LCD_SPI_SDA, bit);
        esp_rom_delay_us(1);
        gpio_set_level(pins::LCD_SPI_SCL, 1);
        esp_rom_delay_us(1);
        gpio_set_level(pins::LCD_SPI_SCL, 0);
    };
    clock_bit(is_data);
    for (int i = 7; i >= 0; --i) clock_bit((byte >> i) & 1);
}

void St7701::send_init_sequence() {
    for (const auto& c : kInit) {
        spi_write9(false, c.cmd);
        for (int i = 0; i < c.len; ++i) spi_write9(true, c.data[i]);
        if (c.delay_ms) delay_ms(c.delay_ms);
    }
}

esp_err_t St7701::init(Tca9554& io) {
    // Bit-bang pins
    gpio_config_t g;
    std::memset(&g, 0, sizeof(g));
    g.pin_bit_mask = (1ULL << pins::LCD_SPI_SDA) | (1ULL << pins::LCD_SPI_SCL);
    g.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&g));
    gpio_set_level(pins::LCD_SPI_SCL, 0);
    gpio_set_level(pins::LCD_SPI_SDA, 0);

    // Hardware reset
    io.set(pins::Exio::LcdReset, false);
    delay_ms(10);
    io.set(pins::Exio::LcdReset, true);
    delay_ms(50);

    // Select, configure, deselect
    io.set(pins::Exio::LcdCs, false);
    delay_ms(10);
    send_init_sequence();
    io.set(pins::Exio::LcdCs, true);

    // Release GPIO1/2 for the TF card.
    gpio_reset_pin(pins::LCD_SPI_SDA);
    gpio_reset_pin(pins::LCD_SPI_SCL);

    ESP_LOGI(TAG, "panel configured, starting RGB peripheral");
    return create_rgb_panel();
}

esp_err_t St7701::create_rgb_panel() {
    esp_lcd_rgb_panel_config_t cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.clk_src = LCD_CLK_SRC_DEFAULT;
    cfg.timings.pclk_hz = kPclkHz;
    cfg.timings.h_res = WIDTH;
    cfg.timings.v_res = HEIGHT;
    cfg.timings.hsync_pulse_width = kHsyncPulse;
    cfg.timings.hsync_back_porch = kHsyncBack;
    cfg.timings.hsync_front_porch = kHsyncFront;
    cfg.timings.vsync_pulse_width = kVsyncPulse;
    cfg.timings.vsync_back_porch = kVsyncBack;
    cfg.timings.vsync_front_porch = kVsyncFront;
    cfg.timings.flags.pclk_active_neg = false;
    cfg.data_width = 16;
    cfg.bits_per_pixel = 16;
    cfg.num_fbs = NUM_FBS;
    cfg.bounce_buffer_size_px = kBounceLines * WIDTH;
    cfg.dma_burst_size = 64;
    cfg.hsync_gpio_num = pins::LCD_HSYNC;
    cfg.vsync_gpio_num = pins::LCD_VSYNC;
    cfg.de_gpio_num = pins::LCD_DE;
    cfg.pclk_gpio_num = pins::LCD_PCLK;
    cfg.disp_gpio_num = GPIO_NUM_NC;
    for (int i = 0; i < 16; ++i) cfg.data_gpio_nums[i] = pins::LCD_DATA[i];
    cfg.flags.fb_in_psram = true;

    esp_err_t err = esp_lcd_new_rgb_panel(&cfg, &panel_);
    if (err != ESP_OK) return err;

    esp_lcd_rgb_panel_event_callbacks_t cbs;
    std::memset(&cbs, 0, sizeof(cbs));
    // Fires when a whole frame buffer has been pushed to the LCD DMA: the
    // reliable end-of-frame signal when bounce buffers are in use.
    cbs.on_frame_buf_complete = &St7701::on_frame_done;
    if ((err = esp_lcd_rgb_panel_register_event_callbacks(panel_, &cbs, this)) != ESP_OK) return err;

    if ((err = esp_lcd_panel_reset(panel_)) != ESP_OK) return err;
    if ((err = esp_lcd_panel_init(panel_)) != ESP_OK) return err;
    return esp_lcd_rgb_panel_get_frame_buffer(panel_, NUM_FBS, &fb_[0], &fb_[1]);
}

IRAM_ATTR bool St7701::on_frame_done(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t*, void* user) {
    auto* self = static_cast<St7701*>(user);
    auto cb = self->frame_done_cb_;
    return cb ? cb(self->frame_done_ctx_) : false;
}

}  // namespace board
