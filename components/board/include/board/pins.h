// Pin map for the Waveshare ESP32-S3-Touch-LCD-2.1 (flat panel variant).
// Source: Waveshare wiki + ESP-IDF demo (ESP32-S3-Touch-LCD-2.1-Test).
#pragma once

#include "driver/gpio.h"

namespace board::pins {

// ---- Shared I2C bus: touch, IO expander, RTC, IMU -------------------------
inline constexpr gpio_num_t I2C_SDA = GPIO_NUM_15;
inline constexpr gpio_num_t I2C_SCL = GPIO_NUM_7;
inline constexpr uint32_t   I2C_HZ  = 400'000;

inline constexpr uint8_t ADDR_CST820   = 0x15;  // touch
inline constexpr uint8_t ADDR_TCA9554  = 0x20;  // IO expander
inline constexpr uint8_t ADDR_PCF85063 = 0x51;  // RTC
inline constexpr uint8_t ADDR_QMI8658  = 0x6B;  // IMU

// ---- Touch ----------------------------------------------------------------
inline constexpr gpio_num_t TOUCH_INT = GPIO_NUM_16;

// ---- ST7701S 3-wire SPI (init only; shared with the TF card afterwards) ---
inline constexpr gpio_num_t LCD_SPI_SDA = GPIO_NUM_1;
inline constexpr gpio_num_t LCD_SPI_SCL = GPIO_NUM_2;

// ---- RGB565 parallel bus ---------------------------------------------------
inline constexpr gpio_num_t LCD_PCLK  = GPIO_NUM_41;
inline constexpr gpio_num_t LCD_DE    = GPIO_NUM_40;
inline constexpr gpio_num_t LCD_VSYNC = GPIO_NUM_39;
inline constexpr gpio_num_t LCD_HSYNC = GPIO_NUM_38;

// data[0..15] = B0..B4, G0..G5, R0..R4 (order expected by esp_lcd RGB driver)
inline constexpr gpio_num_t LCD_DATA[16] = {
    GPIO_NUM_5,  GPIO_NUM_45, GPIO_NUM_48, GPIO_NUM_47, GPIO_NUM_21,               // B
    GPIO_NUM_14, GPIO_NUM_13, GPIO_NUM_12, GPIO_NUM_11, GPIO_NUM_10, GPIO_NUM_9,   // G
    GPIO_NUM_46, GPIO_NUM_3,  GPIO_NUM_8,  GPIO_NUM_18, GPIO_NUM_17,               // R
};

inline constexpr gpio_num_t LCD_BACKLIGHT = GPIO_NUM_6;

// ---- Misc -------------------------------------------------------------------
inline constexpr gpio_num_t BAT_ADC = GPIO_NUM_4;   // ADC1_CH3, 1:3 divider
inline constexpr gpio_num_t SD_MISO = GPIO_NUM_42;  // TF card D0 (CMD=GPIO1, CLK=GPIO2, CS=EXIO4)
inline constexpr gpio_num_t BOOT    = GPIO_NUM_0;

// ---- TCA9554 expander lines (EXIOn on the schematic == bit n-1) ------------
enum class Exio : uint8_t {
    LcdReset  = 0,  // EXIO1
    TouchReset= 1,  // EXIO2
    LcdCs     = 2,  // EXIO3
    SdCs      = 3,  // EXIO4
    ImuInt2   = 4,  // EXIO5 (input)
    ImuInt1   = 5,  // EXIO6 (input)
    RtcInt    = 6,  // EXIO7 (input)
    Buzzer    = 7,  // EXIO8
};

}  // namespace board::pins
