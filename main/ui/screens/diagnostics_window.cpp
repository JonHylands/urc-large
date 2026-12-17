#include "ui/screens/diagnostics_window.h"

#include <cstdio>

#include "esp_heap_caps.h"
#include "ui/backdrop.h"
#include "ui/draw.h"
#include "ui/theme.h"

namespace ui {

namespace {

lv_obj_t* make_swatch(lv_obj_t* parent, lv_color_t c, const char* text, int32_t x) {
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

}  // namespace

DiagnosticsWindow::DiagnosticsWindow(board::Board& b) : Window("DIAGNOSTICS"), board_(b) {}

DiagnosticsWindow::~DiagnosticsWindow() {
    stop_timers();
    if (buzz_off_) lv_timer_delete(buzz_off_);
}

void DiagnosticsWindow::build(lv_obj_t* scr) {
    backdrop::apply(scr, palette().scroll);
    const auto& pal = palette();

    lv_obj_add_event_cb(scr, on_screen_touch, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(scr, on_screen_touch, LV_EVENT_PRESSING, this);
    lv_obj_add_event_cb(scr, on_screen_touch, LV_EVENT_RELEASED, this);

    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, "DIAGNOSTICS");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(title, pal.title, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 62);

    lv_obj_t* sub = lv_label_create(scr);
    lv_label_set_text_fmt(sub, "touch id 0x%02X", board_.touch.chip_id());
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 100);

    // Colour-order check: these must read red, green, blue.
    make_swatch(scr, lv_color_make(255, 0, 0), "R", -70);
    make_swatch(scr, lv_color_make(0, 255, 0), "G", 0);
    make_swatch(scr, lv_color_make(0, 0, 255), "B", 70);

    touch_label_ = lv_label_create(scr);
    lv_label_set_text(touch_label_, "touch -, -");
    lv_obj_align(touch_label_, LV_ALIGN_CENTER, 0, 16);

    status_label_ = lv_label_create(scr);
    lv_label_set_text(status_label_, "");
    lv_obj_set_style_text_align(status_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(status_label_, LV_ALIGN_CENTER, 0, 56);

    slider_ = lv_slider_create(scr);
    lv_obj_set_width(slider_, 260);
    lv_slider_set_range(slider_, 5, 100);
    lv_obj_align(slider_, LV_ALIGN_CENTER, 0, 104);
    lv_obj_set_style_bg_color(slider_, pal.scroll, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider_, pal.scroll, LV_PART_KNOB);
    lv_obj_add_event_cb(slider_, on_brightness, LV_EVENT_VALUE_CHANGED, this);

    bl_label_ = lv_label_create(scr);
    lv_obj_align(bl_label_, LV_ALIGN_CENTER, 0, 132);

    lv_obj_t* beep = lv_button_create(scr);
    lv_obj_set_size(beep, 120, 44);
    lv_obj_align(beep, LV_ALIGN_BOTTOM_MID, 0, -44);
    lv_obj_set_style_bg_color(beep, pal.button, 0);
    lv_obj_add_event_cb(beep, on_beep, LV_EVENT_CLICKED, this);
    lv_obj_t* beep_l = lv_label_create(beep);
    lv_label_set_text(beep_l, "BEEP");
    lv_obj_center(beep_l);

    // Finger marker, on top of everything else on this screen.
    dot_ = lv_obj_create(scr);
    lv_obj_remove_style_all(dot_);
    lv_obj_set_size(dot_, 24, 24);
    lv_obj_set_style_radius(dot_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot_, pal.warning, 0);
    lv_obj_set_style_bg_opa(dot_, LV_OPA_80, 0);
    lv_obj_set_clickable(dot_, false);
    lv_obj_set_hidden(dot_, true);

    if (!buzz_off_) {
        buzz_off_ = lv_timer_create(
            [](lv_timer_t* t) {
                auto* self = static_cast<DiagnosticsWindow*>(lv_timer_get_user_data(t));
                self->board_.buzzer(false);
                lv_timer_pause(t);
            },
            80, this);
        lv_timer_pause(buzz_off_);
    }
}

void DiagnosticsWindow::on_activate() {
    // Brightness can change elsewhere (screensaver, other windows): resync.
    const int level = board_.backlight.get();
    lv_slider_set_value(slider_, level, LV_ANIM_OFF);
    lv_label_set_text_fmt(bl_label_, "backlight %d%%", level);

    update_status();
    if (!status_timer_) {
        status_timer_ = lv_timer_create(
            [](lv_timer_t* t) { static_cast<DiagnosticsWindow*>(lv_timer_get_user_data(t))->update_status(); },
            1000, this);
    }
}

void DiagnosticsWindow::on_deactivate() {
    stop_timers();
    board_.buzzer(false);
}

void DiagnosticsWindow::on_screensaver(bool active) {
    if (active) {
        stop_timers();
    } else {
        on_activate();
    }
}

void DiagnosticsWindow::stop_timers() {
    if (status_timer_) {
        lv_timer_delete(status_timer_);
        status_timer_ = nullptr;
    }
}

void DiagnosticsWindow::update_status() {
    const float v = board_.battery.volts();
    const size_t psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024;
    const size_t sram = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
    char buf[96];
    std::snprintf(buf, sizeof(buf), "batt %.2f V\nsram %u K  psram %u K", v, unsigned(sram), unsigned(psram));
    draw::set_text(status_label_, buf);
    const auto& pal = palette();
    draw::set_text_color(status_label_, v >= 3.7f ? pal.good : v >= 3.4f ? pal.warning : pal.alert);
}

void DiagnosticsWindow::on_screen_touch(lv_event_t* e) {
    auto* self = static_cast<DiagnosticsWindow*>(lv_event_get_user_data(e));
    lv_indev_t* indev = lv_indev_active();
    if (!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        lv_obj_set_hidden(self->dot_, false);
        lv_obj_set_pos(self->dot_, p.x - 12, p.y - 12);
    }
    lv_label_set_text_fmt(self->touch_label_, "touch %d, %d", static_cast<int>(p.x), static_cast<int>(p.y));
}

void DiagnosticsWindow::on_brightness(lv_event_t* e) {
    auto* self = static_cast<DiagnosticsWindow*>(lv_event_get_user_data(e));
    const int v = lv_slider_get_value(self->slider_);
    self->board_.backlight.set(static_cast<uint8_t>(v));
    lv_label_set_text_fmt(self->bl_label_, "backlight %d%%", v);
}

void DiagnosticsWindow::on_beep(lv_event_t* e) {
    auto* self = static_cast<DiagnosticsWindow*>(lv_event_get_user_data(e));
    self->board_.buzzer(true);
    lv_timer_reset(self->buzz_off_);
    lv_timer_resume(self->buzz_off_);
}

}  // namespace ui
