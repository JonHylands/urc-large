// Images embedded in the firmware as JPEGs (assets/, see tools/) and decoded
// once into PSRAM as LVGL RGB565 images.
#pragma once

#include <cstdint>

#include "lvgl.h"

namespace ui::images {

struct Jpeg {
    const char* name;
    const uint8_t* start;
    const uint8_t* end;
};

// 480x480 robot photos for the robot chain.
const Jpeg& crawler();
const Jpeg& pendu();
const Jpeg& roz();
const Jpeg& ttrobot();

// Decoded image, cached after the first call. nullptr if decoding failed.
// Thread-safe, and doesn't touch LVGL objects, so it can run outside gfx::Lock.
const lv_image_dsc_t* get(const Jpeg& jpeg);

// Decode all of them now so the first swipe to each robot doesn't stall.
void preload();

}  // namespace ui::images
