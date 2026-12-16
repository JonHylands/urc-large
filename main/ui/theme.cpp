#include "ui/theme.h"

namespace ui {

namespace {

Palette make_dark() {
    return Palette{
        lv_color_make(0, 0, 0),        // background
        lv_color_make(255, 235, 59),   // title
        lv_color_make(0, 188, 212),    // label
        lv_color_make(76, 175, 80),    // good
        lv_color_make(255, 193, 7),    // warning
        lv_color_make(244, 67, 54),    // alert
        lv_color_make(96, 125, 139),   // button
        lv_color_make(96, 125, 139),   // list
        lv_color_make(0, 150, 136),    // scroll
    };
}

Palette make_light() {
    return Palette{
        lv_color_make(255, 255, 255),  // background
        lv_color_make(33, 150, 243),   // title
        lv_color_make(0, 151, 167),    // label
        lv_color_make(76, 175, 80),    // good
        lv_color_make(255, 193, 7),    // warning
        lv_color_make(255, 87, 34),    // alert
        lv_color_make(158, 158, 158),  // button
        lv_color_make(0, 172, 193),    // list
        lv_color_make(77, 182, 172),   // scroll
    };
}

Palette s_current = make_dark();

}  // namespace

const Palette& palette() { return s_current; }
void use_modern_dark() { s_current = make_dark(); }
void use_modern_light() { s_current = make_light(); }

}  // namespace ui
