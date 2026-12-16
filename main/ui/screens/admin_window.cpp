#include "ui/screens/admin_window.h"

#include <cstdio>
#include <utility>

#include "ui/backdrop.h"
#include "ui/theme.h"

namespace ui {

namespace {
// From the old URC: green ≥ 3.7 V, amber ≥ 3.4 V, red below; above 4.3 V the
// pack is on the charger.
constexpr float kGoodVolts = 3.7f;
constexpr float kWarnVolts = 3.4f;
constexpr float kChargingVolts = 4.3f;
}  // namespace

AdminWindow::AdminWindow(board::Board& b, ChainPtr robots)
    : Window("ADMIN"), board_(b), robots_(std::move(robots)) {}

AdminWindow::~AdminWindow() { stop_timer(); }

void AdminWindow::build(lv_obj_t* scr) {
    const auto& pal = palette();
    backdrop::apply(scr, pal.scroll);

    // The title doubles as the "choose a robot" button, as before.
    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, "UNIVERSAL\nROBOT\nCONFIGURER");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);
    lv_obj_set_style_text_color(title, pal.title, 0);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(title, 6, 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -40);
    lv_obj_set_clickable(title, true);
    lv_obj_set_ext_click_area(title, 20);
    lv_obj_add_event_cb(
        title,
        [](lv_event_t* e) {
            auto* self = static_cast<AdminWindow*>(lv_event_get_user_data(e));
            if (self->robots_) nav().push(self->robots_);
        },
        LV_EVENT_CLICKED, this);

    lv_obj_t* hint = lv_label_create(scr);
    lv_label_set_text(hint, "tap to choose a robot");
    lv_obj_align(hint, LV_ALIGN_CENTER, 0, 60);

    battery_label_ = lv_label_create(scr);
    lv_obj_set_style_text_font(battery_label_, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_align(battery_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(battery_label_, LV_ALIGN_CENTER, 0, 118);
}

void AdminWindow::on_activate() {
    update_battery();
    if (!timer_) {
        timer_ = lv_timer_create(
            [](lv_timer_t* t) { static_cast<AdminWindow*>(lv_timer_get_user_data(t))->update_battery(); }, 1000,
            this);
    }
}

void AdminWindow::on_deactivate() { stop_timer(); }

void AdminWindow::on_screensaver(bool active) {
    if (active) {
        stop_timer();
    } else {
        on_activate();
    }
}

void AdminWindow::stop_timer() {
    if (timer_) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
}

void AdminWindow::update_battery() {
    const auto& pal = palette();
    const float v = board_.battery.volts();
    char buf[48];
    if (v > kChargingVolts) {
        std::snprintf(buf, sizeof(buf), "Batt: %.2fV\ncharging", v);
    } else {
        std::snprintf(buf, sizeof(buf), "Batt: %.2fV", v);
    }
    lv_label_set_text(battery_label_, buf);
    lv_obj_set_style_text_color(battery_label_, v >= kGoodVolts ? pal.good : v >= kWarnVolts ? pal.warning : pal.alert,
                                0);
}

}  // namespace ui
