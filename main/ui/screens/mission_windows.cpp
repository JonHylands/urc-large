#include "ui/screens/mission_windows.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "esp_timer.h"
#include "ui/nav/navigator.h"
#include "ui/theme.h"

namespace ui {

namespace {
constexpr uint32_t kRefreshMs = 200;
constexpr uint32_t kUrcVoltsEvery = 5;  // refreshes (= 1 s)
constexpr int64_t kLinkTimeoutMs = 1500;
constexpr const char* kDeg = "\xC2\xB0";  // °
}  // namespace

// ---------------------------------------------------------------------------
// MissionWindow
// ---------------------------------------------------------------------------

MissionWindow::MissionWindow(board::Board& b, comms::Robot& robot, std::string mission, RunAction run)
    : Window(std::move(mission)), board_(b), robot_(robot), run_(std::move(run)) {}

void MissionWindow::build(lv_obj_t* scr) {
    const auto& pal = palette();

    lv_obj_t* caption = lv_label_create(scr);
    lv_label_set_text_fmt(caption, "%s MISSION", robot_.name().c_str());
    lv_obj_set_style_text_font(caption, &lv_font_montserrat_28, 0);
    lv_obj_align(caption, LV_ALIGN_TOP_MID, 0, 70);

    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, name().c_str());
    lv_obj_set_style_text_font(title, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(title, pal.title, 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -40);

    lv_obj_t* run = lv_button_create(scr);
    lv_obj_set_size(run, 290, 66);
    lv_obj_align(run, LV_ALIGN_CENTER, 0, 70);
    lv_obj_set_style_bg_color(run, pal.button, 0);
    lv_obj_t* l = lv_label_create(run);
    lv_label_set_text(l, "RUN");
    lv_obj_set_style_text_font(l, &lv_font_montserrat_28, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(
        run,
        [](lv_event_t* e) {
            auto* self = static_cast<MissionWindow*>(lv_event_get_user_data(e));
            if (self->run_) {
                self->run_(self->board_, self->robot_, self->name());
            } else {
                nav().push(std::make_shared<RunWindow>(self->board_, self->robot_, self->name()));
            }
        },
        LV_EVENT_CLICKED, this);

    if (!robot_.configured()) {
        lv_obj_t* warn = lv_label_create(scr);
        lv_label_set_text(warn, "no MAC set in secrets.h");
        lv_obj_set_style_text_color(warn, pal.alert, 0);
        lv_obj_align(warn, LV_ALIGN_CENTER, 0, 130);
    }
}

// ---------------------------------------------------------------------------
// RunWindow
// ---------------------------------------------------------------------------

RunWindow::RunWindow(board::Board& b, comms::Robot& robot, std::string mission)
    : Window(std::move(mission)), board_(b), robot_(robot) {}

RunWindow::~RunWindow() { stop_timer(); }

void RunWindow::build(lv_obj_t* scr) {
    const auto& pal = palette();

    // The whole screen is the pause/run toggle (old: invisible button over
    // the middle view). Edge swipes still work: they cancel the press.
    lv_obj_set_clickable(scr, true);
    lv_obj_add_event_cb(
        scr, [](lv_event_t* e) { static_cast<RunWindow*>(lv_event_get_user_data(e))->toggle_pause(); },
        LV_EVENT_CLICKED, this);

    status_ = lv_label_create(scr);
    lv_obj_set_style_text_font(status_, &lv_font_montserrat_40, 0);
    lv_obj_align(status_, LV_ALIGN_TOP_MID, 0, 44);

    clock_ = lv_label_create(scr);
    lv_obj_set_style_text_font(clock_, &lv_font_montserrat_28, 0);
    lv_obj_align(clock_, LV_ALIGN_TOP_MID, 0, 92);

    details_ = lv_label_create(scr);
    lv_obj_set_style_text_font(details_, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_align(details_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(details_, 4, 0);
    lv_obj_align(details_, LV_ALIGN_CENTER, 0, 14);

    link_ = lv_label_create(scr);
    lv_obj_align(link_, LV_ALIGN_BOTTOM_MID, 0, -96);

    // 20 px: the circle is too narrow down here for 28 px.
    volts_ = lv_label_create(scr);
    lv_obj_set_style_text_color(volts_, pal.good, 0);
    lv_obj_align(volts_, LV_ALIGN_BOTTOM_MID, 0, -66);
}

void RunWindow::on_activate() {
    paused_ = true;
    run_ms_ = 0;
    running_since_us_ = 0;
    refresh_count_ = 0;
    urc_volts_ = board_.battery.volts();

    cJSON* extra = cJSON_CreateObject();
    cJSON_AddStringToObject(extra, "mission_name", name().c_str());
    robot_.send_type("MISSION-STARTED", extra);

    nav().set_screensaver_enabled(false);
    refresh();
    if (!timer_) {
        timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<RunWindow*>(lv_timer_get_user_data(t))->refresh(); },
                                 kRefreshMs, this);
    }
}

void RunWindow::on_deactivate() {
    robot_.send_type("MISSION-ENDED");
    nav().set_screensaver_enabled(true);
    stop_timer();
}

void RunWindow::stop_timer() {
    if (timer_) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
}

int64_t RunWindow::elapsed_ms() const {
    int64_t ms = run_ms_;
    if (running_since_us_) ms += (esp_timer_get_time() - running_since_us_) / 1000;
    return ms;
}

void RunWindow::toggle_pause() {
    const int64_t now = esp_timer_get_time();
    if (paused_) {
        running_since_us_ = now;
    } else {
        run_ms_ += (now - running_since_us_) / 1000;
        running_since_us_ = 0;
    }
    paused_ = !paused_;

    cJSON* extra = cJSON_CreateObject();
    cJSON_AddBoolToObject(extra, "paused", paused_);
    robot_.send_type("MISSION-STATUS", extra);
    refresh();
}

void RunWindow::refresh() {
    const auto& pal = palette();
    const comms::Telemetry& t = robot_.telemetry();

    lv_label_set_text(status_, paused_ ? "PAUSED" : "RUNNING");
    lv_obj_set_style_text_color(status_, paused_ ? pal.alert : pal.good, 0);

    const int64_t s = elapsed_ms() / 1000;
    lv_label_set_text_fmt(clock_, "%02d:%02d", int(s / 60), int(s % 60));

    // Middle: whatever this robot reports.
    std::string text;
    char line[64];
    std::snprintf(line, sizeof(line), "NAV: %s", t.nav.empty() ? "---" : t.nav.c_str());
    text += line;
    if (t.has_target) {
        std::snprintf(line, sizeof(line), "\n%s", t.target_name.empty() ? "Target" : ("Target " + t.target_name).c_str());
        text += line;
        if (t.has_pos) {
            const float dx = t.tx - t.x, dy = t.ty - t.y;
            float bearing = std::atan2(dx, dy) * 180.0f / float(M_PI);
            if (bearing < 0) bearing += 360.0f;
            std::snprintf(line, sizeof(line), ": %.1fm @ %.0f%s", std::hypot(dx, dy), bearing, kDeg);
            text += line;
        }
    }
    if (t.has_pos) {
        std::snprintf(line, sizeof(line), "\nPos %.1f, %.1f", t.x, t.y);
        text += line;
    }
    if (t.has_heading) {
        std::snprintf(line, sizeof(line), "%sHdg %.0f%s", t.has_pos ? "   " : "\n", t.heading, kDeg);
        text += line;
    }
    if (t.has_obstacle) {
        std::snprintf(line, sizeof(line), "\nObstacles: %d", t.obstacle);
        text += line;
    }
    if (t.has_gps) {
        static const char* kFix[] = {"no fix", "GPS", "DGPS"};
        std::snprintf(line, sizeof(line), "\nGPS %d sats, %s", t.gps_sats,
                      t.gps_fix >= 0 && t.gps_fix <= 2 ? kFix[t.gps_fix] : "?");
        text += line;
    }
    if (!t.state.empty()) {
        std::snprintf(line, sizeof(line), "\n%s", t.state.c_str());
        text += line;
    }
    lv_label_set_text(details_, text.c_str());

    // Link health.
    const int64_t since = robot_.ms_since_heard();
    if (!robot_.configured()) {
        lv_label_set_text(link_, "no MAC configured");
        lv_obj_set_style_text_color(link_, pal.alert, 0);
    } else if (since < 0) {
        lv_label_set_text(link_, "waiting for robot...");
        lv_obj_set_style_text_color(link_, pal.warning, 0);
    } else if (since > kLinkTimeoutMs) {
        lv_label_set_text_fmt(link_, "NO LINK (%d s)", int(since / 1000));
        lv_obj_set_style_text_color(link_, pal.alert, 0);
    } else {
        lv_label_set_text_fmt(link_, "link ok  %d dBm", robot_.rssi());
        lv_obj_set_style_text_color(link_, pal.good, 0);
    }

    if (++refresh_count_ % kUrcVoltsEvery == 0) urc_volts_ = board_.battery.volts();
    if (t.has_volts) {
        lv_label_set_text_fmt(volts_, "Robot %.1fV   URC %.2fV", t.volts, urc_volts_);
    } else {
        lv_label_set_text_fmt(volts_, "URC %.2fV", urc_volts_);
    }
}

}  // namespace ui
