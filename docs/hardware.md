# Hardware: Waveshare ESP32-S3-Touch-LCD-2.1

Sources: Waveshare wiki and product page, the ESP-IDF demo `ESP32-S3-Touch-LCD-2.1-Test` from
`ESP32-S3-Touch-LCD-2.1-Demo.zip`, and the schematic. The code's pin map is
`components/board/include/board/pins.h`.

| Item | Detail |
|---|---|
| MCU | ESP32-S3R8: 16 MB flash, 8 MB octal PSRAM |
| LCD | 2.1" round IPS, 480×480, ST7701S. RGB565 parallel bus; the panel is configured over 3-wire 9-bit SPI |
| RGB timing | PCLK 18 MHz. HSYNC pulse/back/front 8/10/50, VSYNC pulse/back/front 3/8/8 (from Waveshare's demo) |
| Touch | CST820 at I2C 0x15, single touch. INT on GPIO16, RST on EXIO2 |
| I2C | SDA 15, SCL 7, 400 kHz. Shared by touch (0x15), TCA9554 (0x20), PCF85063 RTC (0x51), QMI8658 IMU (0x6B) |
| IO expander | TCA9554. EXIO1 LCD_RST, EXIO2 TP_RST, EXIO3 LCD_CS, EXIO4 SD_CS, EXIO5 IMU_INT2, EXIO6 IMU_INT1, EXIO7 RTC_INT, EXIO8 buzzer |
| Backlight | GPIO6, PWM (LEDC) |
| Battery | GPIO4 (ADC1_CH3) through a 1:3 divider. Waveshare trims the result by ÷0.9945 |
| TF card | MISO GPIO42, MOSI GPIO1, CLK GPIO2, CS EXIO4 |
| USB | One Type-C port. The wiki says it goes through a CH343P USB-UART bridge, but this unit enumerates as the S3's native USB-Serial/JTAG (`303a:1001`). The console is configured for that |

## Gotchas

- **GPIO1 and GPIO2 are shared** between the LCD's init SPI and the TF card. The driver bit-bangs the
  panel init, then calls `gpio_reset_pin` on both, so an SPI host can take them over for the SD card later.
- **The CST820 autosleeps.** We write `0xFE = 1` to keep it awake. Revisit this when adding power
  management, since INT on GPIO16 can wake the ESP32.
- **RGB panel drift or tearing with PSRAM frame buffers.** It's handled by a bounce buffer (10 lines),
  `SPIRAM_XIP_FROM_PSRAM`, a 64 KB data cache and `LCD_RGB_ISR_IRAM_SAFE`. Flash writes (NVS, LittleFS)
  are the usual trigger if it comes back.
- The vendor init sends `COLMOD 0x66` (18-bit), even though the bus is wired 16-bit. Kept as-is because
  it's known to work.
- There are two panel variants: flat (2.1) and 2.5D curved (2.1B). This pin map is for the flat one.
