#include "ui/bringup_screen.h"

#include <cstdio>

#include "esp_heap_caps.h"
#include "lvgl.h"
#include "ui/theme.h"

namespace ui {

namespace {

struct State {
    board::Board* board = nullptr;
    lv_obj_t* touch_label = nullptr;
    lv_obj_t* status_label = nullptr;
    lv_obj_t* dot = nullptr;
    lv_obj_t* bl_label = nullptr;
    lv_timer_t* buzz_off = nullptr;
};
State s;

lv_obj_t* make_swatch(lv_obj_t* parent, lv_color_t c, const char* text, int x) {
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 56, 56);
    lv_obj_set_style_bg_color(box, c, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 8, 0);
    lv_obj_align(box, LV_ALIGN_CENTER, x, -40);
    lv_obj_set_clickable(box, false);
    lv_obj_t* l = lv_label_create(box);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_center(l);
    return box;
}

void on_screen_touch(lv_event_t* e) {
    lv_indev_t* indev = lv_indev_active();
    if (!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        lv_obj_set_hidden(s.dot, false);
        lv_obj_set_pos(s.dot, p.x - 12, p.y - 12);
    }
    lv_label_set_text_fmt(s.touch_label, "touch %d, %d", static_cast<int>(p.x), static_cast<int>(p.y));
}

void on_brightness(lv_event_t* e) {
    auto* slider = static_cast<lv_obj_t*>(lv_event_get_target(e));
    const int v = lv_slider_get_value(slider);
    s.board->backlight.set(static_cast<uint8_t>(v));
    lv_label_set_text_fmt(s.bl_label, "backlight %d%%", v);
}

void buzz_off_cb(lv_timer_t* t) {
    s.board->buzzer(false);
    lv_timer_pause(t);
}

void on_beep(lv_event_t*) {
    s.board->buzzer(true);
    lv_timer_reset(s.buzz_off);
    lv_timer_resume(s.buzz_off);
}

void status_timer_cb(lv_timer_t*) {
    const float v = s.board->battery.volts();
    const size_t psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024;
    const size_t sram = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
    char buf[96];
    std::snprintf(buf, sizeof(buf), "batt %.2f V\nsram %u K  psram %u K", v, unsigned(sram), unsigned(psram));
    lv_label_set_text(s.status_label, buf);
    const auto& pal = palette();
    lv_obj_set_style_text_color(s.status_label, v >= 3.7f ? pal.good : v >= 3.4f ? pal.warning : pal.alert, 0);
}

}  // namespace

void show_bringup_screen(board::Board& b, uint8_t brightness) {
    s.board = &b;
    const auto& pal = palette();

    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(scr, pal.background, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(scr, false);
    lv_obj_add_event_cb(scr, on_screen_touch, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(scr, on_screen_touch, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(scr, on_screen_touch, LV_EVENT_RELEASED, nullptr);

    // Edge ring: should sit exactly on the bezel if the panel is centred.
    lv_obj_t* ring = lv_arc_create(scr);
    lv_obj_set_size(ring, 480, 480);
    lv_obj_center(ring);
    lv_arc_set_bg_angles(ring, 0, 360);
    lv_arc_set_value(ring, 0);
    lv_obj_remove_style(ring, nullptr, LV_PART_KNOB);
    lv_obj_set_clickable(ring, false);
    lv_obj_set_style_arc_width(ring, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_color(ring, pal.scroll, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring, 0, LV_PART_INDICATOR);

    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, "URC-LARGE");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);
    lv_obj_set_style_text_color(title, pal.title, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 56);

    lv_obj_t* sub = lv_label_create(scr);
    lv_label_set_text_fmt(sub, "bring-up  |  touch id 0x%02X", b.touch.chip_id());
    lv_obj_set_style_text_color(sub, pal.label, 0);
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 108);

    // Colour-order check: these must read red, green, blue.
    make_swatch(scr, lv_color_make(255, 0, 0), "R", -70);
    make_swatch(scr, lv_color_make(0, 255, 0), "G", 0);
    make_swatch(scr, lv_color_make(0, 0, 255), "B", 70);

    s.touch_label = lv_label_create(scr);
    lv_label_set_text(s.touch_label, "touch -, -");
    lv_obj_set_style_text_color(s.touch_label, pal.label, 0);
    lv_obj_align(s.touch_label, LV_ALIGN_CENTER, 0, 16);

    s.status_label = lv_label_create(scr);
    lv_label_set_text(s.status_label, "");
    lv_obj_set_style_text_align(s.status_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s.status_label, LV_ALIGN_CENTER, 0, 56);

    lv_obj_t* slider = lv_slider_create(scr);
    lv_obj_set_width(slider, 260);
    lv_slider_set_range(slider, 5, 100);
    lv_slider_set_value(slider, brightness, LV_ANIM_OFF);
    lv_obj_align(slider, LV_ALIGN_CENTER, 0, 104);
    lv_obj_set_style_bg_color(slider, pal.scroll, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, pal.scroll, LV_PART_KNOB);
    lv_obj_add_event_cb(slider, on_brightness, LV_EVENT_VALUE_CHANGED, nullptr);

    s.bl_label = lv_label_create(scr);
    lv_label_set_text_fmt(s.bl_label, "backlight %d%%", brightness);
    lv_obj_set_style_text_color(s.bl_label, pal.label, 0);
    lv_obj_align(s.bl_label, LV_ALIGN_CENTER, 0, 132);

    lv_obj_t* beep = lv_button_create(scr);
    lv_obj_set_size(beep, 120, 44);
    lv_obj_align(beep, LV_ALIGN_BOTTOM_MID, 0, -36);
    lv_obj_set_style_bg_color(beep, pal.button, 0);
    lv_obj_add_event_cb(beep, on_beep, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* beep_l = lv_label_create(beep);
    lv_label_set_text(beep_l, "BEEP");
    lv_obj_center(beep_l);

    // Finger marker, on top of everything.
    s.dot = lv_obj_create(scr);
    lv_obj_remove_style_all(s.dot);
    lv_obj_set_size(s.dot, 24, 24);
    lv_obj_set_style_radius(s.dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s.dot, pal.warning, 0);
    lv_obj_set_style_bg_opa(s.dot, LV_OPA_80, 0);
    lv_obj_set_clickable(s.dot, false);
    lv_obj_set_hidden(s.dot, true);

    s.buzz_off = lv_timer_create(buzz_off_cb, 80, nullptr);
    lv_timer_set_repeat_count(s.buzz_off, -1);
    lv_timer_pause(s.buzz_off);

    lv_timer_t* status = lv_timer_create(status_timer_cb, 1000, nullptr);
    status_timer_cb(status);

    lv_screen_load(scr);
}

}  // namespace ui
