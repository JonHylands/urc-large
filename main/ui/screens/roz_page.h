// Shared by Roz's SENSORS and SERVOS screens: a page on a SensorSession that
// refreshes at 10 Hz and says "waiting for Roz..." while nothing comes, and
// the small widgets the pages use.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ui/backdrop.h"
#include "ui/draw.h"
#include "ui/nav/navigator.h"
#include "ui/screens/roz_draw.h"
#include "ui/screens/roz_sensors.h"
#include "ui/theme.h"

namespace ui::rozpage {

using namespace roz_draw;

inline constexpr uint32_t kRefreshMs = 100;  // sensors come at 10 Hz

inline lv_color_t temp_color(int c) {
    const Palette& p = palette();
    return c >= 65 ? p.alert : (c >= 50 ? p.warning : p.good);
}

inline lv_color_t volts_color(float v) {
    const Palette& p = palette();
    return v < 10.5f ? p.alert : (v < 11.1f ? p.warning : p.good);
}

inline lv_obj_t* make_title(lv_obj_t* scr, const char* text, int32_t y = 36) {
    lv_obj_t* t = make_label(scr, &lv_font_montserrat_20, palette().title);
    lv_label_set_text(t, text);
    lv_obj_set_style_text_letter_space(t, 2, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, y);
    return t;
}

inline lv_obj_t* make_note(lv_obj_t* scr, const char* text, int32_t y) {
    lv_obj_t* l = make_label(scr, &lv_font_montserrat_14, kDim);
    lv_label_set_text(l, text);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

// A rounded button; `cb` gets `user`.
inline lv_obj_t* make_button(lv_obj_t* scr, const char* text, int32_t w, int32_t h, int32_t y, lv_event_cb_t cb, void* user,
                      lv_obj_t** label_out = nullptr) {
    lv_obj_t* b = lv_button_create(scr);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_color(b, palette().button, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_lighten(palette().button, 40), LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, kConeBgEdge, LV_STATE_DISABLED);
    lv_obj_set_style_text_color(b, lv_color_white(), 0);
    lv_obj_set_style_text_color(b, palette().button, LV_STATE_DISABLED);
    lv_obj_t* l = lv_label_create(b);  // inherits the button's text colour
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    if (label_out) *label_out = l;
    return b;
}

class SensorPage : public Window {
public:
    SensorPage(std::string name, std::shared_ptr<SensorSession> session)
        : Window(std::move(name)), session_(std::move(session)) {}
    ~SensorPage() override { stop(); }

    void on_activate() override {
        refresh();
        if (!timer_) {
            timer_ = lv_timer_create(
                [](lv_timer_t* t) { static_cast<SensorPage*>(lv_timer_get_user_data(t))->refresh(); }, kRefreshMs,
                this);
        }
    }
    void on_deactivate() override { stop(); }

protected:
    virtual void build_page(lv_obj_t* scr) = 0;
    virtual void refresh_page() = 0;

    void build(lv_obj_t* scr) override {
        backdrop::apply(scr, kRoz);
        build_page(scr);
        waiting_ = make_label(scr, &lv_font_montserrat_14, palette().warning);
        lv_label_set_text(waiting_, "waiting for Roz...");
        lv_obj_align(waiting_, LV_ALIGN_TOP_MID, 0, waiting_y());
    }

    // Where "waiting for Roz..." goes: under the title, unless the page has something there.
    virtual int32_t waiting_y() const { return 62; }

    // Whether "waiting for Roz..." shows while nothing comes (the POWER page: not once Roz is halting).
    virtual bool show_waiting() const { return true; }

    SensorSession& session() { return *session_; }
    std::shared_ptr<SensorSession> session_ptr() const { return session_; }
    const RozSensors& s() const { return session_->sensors(); }

    // Whether what a drawing shows (`now`, its inputs rounded to what can
    // be seen) differs from what it showed last; remembers `now`. Pages
    // redraw only then, and only their drawing's region: every page used
    // to redraw the whole screen ten times a second.
    static bool changed(std::vector<int32_t>& last, std::vector<int32_t> now) {
        if (now == last) return false;
        last = std::move(now);
        return true;
    }

    void refresh() {
        if (!built()) return;
        lv_obj_set_hidden(waiting_, session_->fresh() || !show_waiting());
        refresh_page();
    }

private:
    void stop() {
        if (timer_) {
            lv_timer_delete(timer_);
            timer_ = nullptr;
        }
    }

    std::shared_ptr<SensorSession> session_;
    lv_timer_t* timer_ = nullptr;
    lv_obj_t* waiting_ = nullptr;
};

}  // namespace ui::rozpage
