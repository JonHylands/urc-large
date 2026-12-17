#include "devconsole.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "comms/link.h"
#include "lvgl.h"
#include "lvgl_port.h"
#include "mbedtls/base64.h"

namespace devconsole {

namespace {

constexpr const char* TAG = "devcon";
constexpr int kW = 480, kH = 480;
constexpr TickType_t kStep = pdMS_TO_TICKS(20);

void write_all(const void* data, size_t len) {
    const auto* p = static_cast<const uint8_t*>(data);
    while (len) {
        const int n = usb_serial_jtag_write_bytes(p, len > 256 ? 256 : len, pdMS_TO_TICKS(500));
        if (n <= 0) return;  // host not reading
        p += n;
        len -= size_t(n);
    }
}

void say(const char* text) { write_all(text, std::strlen(text)); }

// Press at (x0, y0), move to (x1, y1) over `ms`, hold `hold_ms`, release.
void stroke(int x0, int y0, int x1, int y1, int ms, int hold_ms) {
    const int steps = ms > 0 ? ms / 20 : 0;
    gfx::inject_touch(true, x0, y0);
    vTaskDelay(kStep * 2);
    for (int i = 1; i <= steps; ++i) {
        gfx::inject_touch(true, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps);
        vTaskDelay(kStep);
    }
    if (hold_ms > 0) vTaskDelay(pdMS_TO_TICKS(hold_ms));
    gfx::inject_touch(false, x1, y1);
    vTaskDelay(kStep * 3);
    gfx::stop_injecting();
}

// The current frame as base64 RGB565 (little-endian), between marker lines.
// It goes in pieces, each copied from the frame under the lock, so it needs no
// full-screen copy: with the SENSORS pages' baked backdrops (2.25 MB) there's
// no 460 KB block free. If the screen changes while it's sent, the picture
// can be mixed between the two frames.
void snap() {
    const size_t bytes = kW * kH * 2;
    constexpr size_t kChunk = 57 * 64;  // multiple of 3: no padding mid-stream
    static uint8_t piece[kChunk];
    static unsigned char out[kChunk / 3 * 4 + 4];  // too big for the task's stack
    {
        gfx::Lock lock;
        if (!gfx::last_frame()) {
            say("ERR no frame yet\n");
            return;
        }
    }
    // Log lines from other tasks would land in the middle of the data.
    const esp_log_level_t level = esp_log_level_get("*");
    esp_log_level_set("*", ESP_LOG_NONE);
    char header[48];
    std::snprintf(header, sizeof(header), "\nSNAP %d %d rgb565\n", kW, kH);
    say(header);
    for (size_t off = 0; off < bytes; off += kChunk) {
        const size_t n = bytes - off < kChunk ? bytes - off : kChunk;
        {
            gfx::Lock lock;
            std::memcpy(piece, reinterpret_cast<const uint8_t*>(gfx::last_frame()) + off, n);
        }
        size_t olen = 0;
        mbedtls_base64_encode(out, sizeof(out), &olen, piece, n);
        write_all(out, olen);
    }
    say("\nSNAPEND\n");
    esp_log_level_set("*", level);
}

void handle(const std::string& line) {
    int a[6] = {};
    if (line == "snap") {
        snap();
    } else if (line == "mem") {
        // Free memory: PSRAM and internal RAM, total and the largest block.
        char buf[160];
        lv_mem_monitor_t lv{};
        {
            gfx::Lock lock;
            lv_mem_monitor(&lv);
        }
        std::snprintf(buf, sizeof(buf), "MEM psram %u largest %u internal %u largest %u lvgl %u/%u frag %u%%\nOK\n",
                      unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                      unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)),
                      unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                      unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
                      unsigned(lv.free_size), unsigned(lv.total_size), unsigned(lv.frag_pct));
        say(buf);
    } else if (line.rfind("rx ", 0) == 0) {
        // rx ROBOT {json}: as if ROBOT had sent it
        const size_t sp = line.find(' ', 3);
        const bool ok = sp != std::string::npos &&
                        comms::Link::get().inject(line.substr(3, sp - 3), line.c_str() + sp + 1);
        say(ok ? "OK\n" : "ERR rx: unknown robot or bad packet\n");
    } else if (line.rfind("rxskip ", 0) == 0) {
        // rxskip N ROBOT {json}: as rx, but fragment N is lost (tests rejoining)
        int skip = -1, at = 0;
        const size_t sp = line.find(' ', 7);
        const size_t sp2 = sp == std::string::npos ? sp : line.find(' ', sp + 1);
        const bool ok = std::sscanf(line.c_str(), "rxskip %d %n", &skip, &at) == 1 && sp2 != std::string::npos &&
                        comms::Link::get().inject(line.substr(sp + 1, sp2 - sp - 1), line.c_str() + sp2 + 1, skip);
        say(ok ? "OK\n" : "ERR rxskip: unknown robot or bad packet\n");
    } else if (line.rfind("tx ", 0) == 0) {
        // tx ROBOT {json}: send it to ROBOT (split if long)
        const size_t sp = line.find(' ', 3);
        comms::Robot* r = sp == std::string::npos ? nullptr : comms::Link::get().find(line.substr(3, sp - 3));
        cJSON* obj = r ? cJSON_Parse(line.c_str() + sp + 1) : nullptr;
        const bool ok = obj && r->send(obj);
        cJSON_Delete(obj);
        say(ok ? "OK\n" : "ERR tx: unknown robot, bad JSON or send failed\n");
    } else if (std::sscanf(line.c_str(), "tap %d %d", &a[0], &a[1]) == 2) {
        stroke(a[0], a[1], a[0], a[1], 0, 60);
        say("OK\n");
    } else if (std::sscanf(line.c_str(), "swipe %d %d %d %d %d", &a[0], &a[1], &a[2], &a[3], &a[4]) == 5) {
        stroke(a[0], a[1], a[2], a[3], a[4], 0);
        say("OK\n");
    } else if (std::sscanf(line.c_str(), "hold %d %d %d %d %d %d", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) == 6) {
        stroke(a[0], a[1], a[2], a[3], a[4], a[5]);
        say("OK\n");
    } else if (!line.empty()) {
        say("ERR commands: snap | mem | tap X Y | swipe X0 Y0 X1 Y1 MS | hold X0 Y0 X1 Y1 MS HOLD_MS | rx ROBOT JSON | rxskip N ROBOT JSON | tx ROBOT JSON\n");
    }
}

void task(void*) {
    std::string line;
    char buf[64];
    for (;;) {
        const int n = usb_serial_jtag_read_bytes(buf, sizeof(buf), portMAX_DELAY);
        for (int i = 0; i < n; ++i) {
            if (buf[i] == '\n' || buf[i] == '\r') {
                handle(line);
                line.clear();
            } else if (line.size() < 4200) {  // rx can carry a long (fragmented) packet
                line += buf[i];
            }
        }
    }
}

}  // namespace

void start() {
    usb_serial_jtag_driver_config_t cfg = {.tx_buffer_size = 4096, .rx_buffer_size = 4096};
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) {
        ESP_LOGW(TAG, "USB serial driver install failed: no dev console");
        return;
    }
    usb_serial_jtag_vfs_use_driver();  // logs go through the driver too, so they don't fight it
    xTaskCreatePinnedToCore(task, "devcon", 4096, nullptr, 2, nullptr, 0);
    ESP_LOGI(TAG, "dev console ready (snap, tap, swipe, hold)");
}

}  // namespace devconsole
