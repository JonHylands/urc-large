// LVGL 9 glue: display (direct mode on the panel's two PSRAM frame buffers,
// swapped on end-of-frame), touch input, tick, and the LVGL task.
#pragma once

#include "board/board.h"
#include "esp_err.h"

namespace gfx {

// Initialise LVGL and start its task (core 1). Call once, after board init.
esp_err_t start(board::Board& b);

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
