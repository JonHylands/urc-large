// LVGL 9 glue: display (direct mode on the panel's two PSRAM frame buffers,
// swapped on end-of-frame), touch input, tick, and the LVGL task.
#pragma once

#include <functional>

#include "board/board.h"
#include "esp_err.h"
#include "lvgl.h"

namespace gfx {

// Initialise LVGL and start its task (core 1). Call once, after board init.
esp_err_t start(board::Board& b);

// Sees every raw touch sample before LVGL does (runs in the LVGL task, inside
// the indev read). Returns the pressed state LVGL should see, so it can
// swallow touches (screensaver wake) or watch for edge swipes.
using InputFilter = std::function<bool(lv_indev_t* indev, bool pressed, lv_point_t point)>;
void set_input_filter(InputFilter filter);

// Development: drive the touch input from somewhere else (devconsole).
// While injecting, the touch chip is ignored; the input filter still runs.
void inject_touch(bool pressed, int32_t x, int32_t y);
void stop_injecting();

// The RGB565 frame most recently sent to the panel (480 x 480). Read it
// under a Lock.
const uint16_t* last_frame();

// LVGL is not thread-safe. Any task other than the LVGL task must hold a
// Lock while touching LVGL objects. Recursive, so nesting is fine.
class Lock {
public:
    Lock();
    ~Lock();
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
};

}  // namespace gfx
