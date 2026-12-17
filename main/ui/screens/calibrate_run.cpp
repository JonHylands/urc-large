#include "ui/screens/calibrate_run.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>
#include <utility>

#include "esp_log.h"
#include "ui/backdrop.h"
#include "ui/draw.h"
#include "ui/theme.h"

namespace ui {

using namespace draw;

namespace {

constexpr const char* TAG = "calib";
constexpr uint32_t kRefreshMs = 200;
constexpr uint32_t kEndHoldMs = 1000;

// Feedback page layout (480 x 480; the bottom swipe zone starts at y 400).
constexpr lv_point_t kRingC = {240, 196};
constexpr int32_t kRingR = 84;
constexpr int32_t kRingW = 14;
constexpr int32_t kButtonY = 368;

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// What the two pages share: the mission, and whether it has been started.
class CalibSession {
public:
    CalibSession(comms::Robot& robot, std::string category, comms::Mission mission, lv_color_t accent)
        : robot_(robot), category_(std::move(category)), mission_(std::move(mission)), accent_(accent) {
        robot_.reset_calib();
        Navigator::get().set_screensaver_enabled(false);
    }
    ~CalibSession() {
        if (started_) robot_.send_type("MISSION-ENDED");
        Navigator::get().set_screensaver_enabled(true);
        ESP_LOGI(TAG, "%s: '%s' closed%s", robot_.name().c_str(), mission_.name.c_str(),
                 started_ ? "" : " (never started)");
    }
    CalibSession(const CalibSession&) = delete;
    CalibSession& operator=(const CalibSession&) = delete;

    void start() {
        if (started_) return;
        robot_.reset_calib();
        cJSON* extra = cJSON_CreateObject();
        cJSON_AddStringToObject(extra, "mission_name", mission_.name.c_str());
        cJSON_AddStringToObject(extra, "cat", category_.c_str());
        started_ = robot_.send_type("MISSION-STARTED", extra);
        if (!started_) ESP_LOGW(TAG, "MISSION-STARTED not sent");
    }
    void save() { robot_.send_type("CALIBRATE-SAVE"); }

    bool started() const { return started_; }
    comms::Robot& robot() { return robot_; }
    const comms::Mission& mission() const { return mission_; }
    lv_color_t accent() const { return accent_; }
    std::string caption() const { return upper(robot_.name() + " " + category_); }

private:
    comms::Robot& robot_;
    std::string category_;
    comms::Mission mission_;
    lv_color_t accent_;
    bool started_ = false;
};

using SessionPtr = std::shared_ptr<CalibSession>;

// A rounded button with a label, `w` wide, centred on `c`.
lv_obj_t* make_button(lv_obj_t* parent, lv_point_t c, int32_t w, const char* text, lv_color_t accent,
                      lv_obj_t** label_out) {
    lv_obj_t* b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, 60);
    lv_obj_set_pos(b, c.x - w / 2, c.y - 30);
    lv_obj_set_style_radius(b, 30, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, kConeBg, 0);
    lv_obj_set_style_bg_color(b, mix(kConeBg, accent, 0.35f), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 3, 0);
    lv_obj_set_style_border_color(b, accent, 0);
    lv_obj_set_style_border_color(b, palette().panel_edge, LV_STATE_DISABLED);
    lv_obj_t* l = make_label(b, &lv_font_montserrat_20, kText);
    lv_obj_set_style_text_letter_space(l, 3, 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    if (label_out) *label_out = l;
    return b;
}

class CalibPage : public Window {
public:
    CalibPage(std::string name, SessionPtr session) : Window(std::move(name)), session_(std::move(session)) {}
    uint32_t pop_hold_ms() const override { return kEndHoldMs; }
    const char* pop_hold_hint() const override { return "hold to leave calibration"; }

protected:
    void build_header(lv_obj_t* scr, const lv_font_t* title_font, int32_t title_y) {
        backdrop::apply(scr, session_->accent());
        lv_obj_t* caption = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_obj_set_style_text_letter_space(caption, 4, 0);
        lv_label_set_text(caption, session_->caption().c_str());
        place(caption, {240, 48});
        lv_obj_t* title = make_label(scr, title_font, palette().title);
        lv_obj_set_width(title, 340);
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        lv_label_set_text(title, session_->mission().name.c_str());
        place(title, {240, title_y});
    }

    SessionPtr session_;
};

// ---- instructions ----

class InstructionsPage : public CalibPage {
public:
    using CalibPage::CalibPage;

    void on_activate() override {
        if (start_label_) set_text(start_label_, session_->started() ? "NEXT" : "START");
    }

protected:
    void build(lv_obj_t* scr) override {
        build_header(scr, &lv_font_montserrat_40, 98);
        const comms::Mission& m = session_->mission();
        std::string text;
        if (m.steps.empty()) {
            text = m.desc.empty() ? "Press START, then follow the robot." : m.desc;
        } else {
            for (size_t i = 0; i < m.steps.size(); ++i) {
                char n[16];
                std::snprintf(n, sizeof(n), "%u.  ", unsigned(i + 1));
                text += (i ? "\n" : "") + std::string(n) + m.steps[i];
            }
        }
        lv_obj_t* steps = make_label(scr, &lv_font_montserrat_20, kText);
        lv_obj_set_width(steps, 340);
        lv_label_set_long_mode(steps, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(steps, m.steps.empty() ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_style_text_line_space(steps, 6, 0);
        lv_label_set_text(steps, text.c_str());
        lv_obj_set_style_max_height(steps, 196, 0);  // y 136..332: above the button
        lv_obj_set_pos(steps, 70, 136);

        lv_obj_t* start = make_button(scr, {240, kButtonY}, 200, "START", session_->accent(), &start_label_);
        lv_obj_add_event_cb(
            start,
            [](lv_event_t* e) {
                auto* self = static_cast<InstructionsPage*>(lv_event_get_user_data(e));
                self->session_->start();
                nav().next();  // the feedback page
            },
            LV_EVENT_CLICKED, this);
    }

private:
    lv_obj_t* start_label_ = nullptr;
};

// ---- feedback ----

class FeedbackPage : public CalibPage {
public:
    using CalibPage::CalibPage;
    ~FeedbackPage() override { stop(); }

    void on_activate() override {
        refresh();
        if (!timer_) {
            timer_ = lv_timer_create(
                [](lv_timer_t* t) { static_cast<FeedbackPage*>(lv_timer_get_user_data(t))->refresh(); }, kRefreshMs,
                this);
        }
    }
    void on_deactivate() override { stop(); }
    void on_screensaver(bool) override {}  // (it's off while calibrating)

protected:
    void build(lv_obj_t* scr) override {
        build_header(scr, &lv_font_montserrat_28, 92);
        ring_ = make_canvas(
            scr, [](lv_event_t* e) { static_cast<FeedbackPage*>(lv_event_get_user_data(e))->draw(e); }, this);

        percent_ = make_label(scr, &lv_font_montserrat_40, kText);
        lv_label_set_text(percent_, "");
        quality_ = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_obj_set_style_text_letter_space(quality_, 2, 0);
        lv_label_set_text(quality_, "");

        msg_ = make_label(scr, &lv_font_montserrat_20, kText);
        lv_obj_set_width(msg_, 330);
        lv_label_set_long_mode(msg_, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_max_height(msg_, 52, 0);  // two lines
        lv_label_set_text(msg_, "");
        lv_obj_set_pos(msg_, 75, 292);

        lv_obj_t* cancel = make_button(scr, {163, kButtonY}, 140, "CANCEL", palette().alert, nullptr);
        lv_obj_add_event_cb(cancel, [](lv_event_t*) { Navigator::get().pop(); }, LV_EVENT_CLICKED, nullptr);
        save_ = make_button(scr, {317, kButtonY}, 140, "SAVE", session_->accent(), &save_label_);
        lv_obj_add_event_cb(
            save_,
            [](lv_event_t* e) {
                auto* self = static_cast<FeedbackPage*>(lv_event_get_user_data(e));
                if (!self->session_->started()) {
                    self->session_->start();
                } else {
                    self->session_->save();
                    self->save_sent_ = true;
                }
                self->refresh();
            },
            LV_EVENT_CLICKED, this);
    }

private:
    void stop() {
        if (timer_) {
            lv_timer_delete(timer_);
            timer_ = nullptr;
        }
    }

    void draw(lv_event_t* e) {
        const Painter p = painter_for(e);
        const lv_color_t accent = session_->accent();
        p.ring(kRingC, kRingR, kRingW, kConeBg);
        const lv_color_t col = drawn_saved_ ? palette().good : accent;
        if (drawn_progress_ >= 100) {
            p.ring(kRingC, kRingR, kRingW, col);  // (an arc from 0 to 360 draws nothing)
        } else if (drawn_progress_ > 0) {
            p.arc(kRingC, kRingR, kRingW, 0, 360.0f * float(drawn_progress_) / 100.0f, col, LV_OPA_COVER, true);
        }
    }

    void refresh() {
        const Palette& pal = palette();
        const comms::CalibStatus& c = session_->robot().calib();
        const bool started = session_->started();
        const int progress = started && c.active ? std::max(0, std::min(100, c.progress)) : 0;
        if (progress != drawn_progress_ || c.saved != drawn_saved_) {
            drawn_progress_ = progress;
            drawn_saved_ = c.saved;
            invalidate_ring(ring_, kRingC, kRingR - kRingW - 1, kRingR + 1);
        }

        char buf[48];
        if (!started) {
            set_text(percent_, "--");
        } else {
            std::snprintf(buf, sizeof(buf), "%d%%", progress);
            set_text(percent_, buf);
        }
        place(percent_, {kRingC.x, kRingC.y - 8});

        if (started && c.active && c.quality >= 0) {
            static const char* kWords[] = {"UNRELIABLE", "LOW", "MEDIUM", "HIGH"};  // the quality
            const int q = std::min(3, c.quality);
            set_text(quality_, kWords[q]);
            set_text_color(quality_, q >= 3 ? pal.good : (q >= 2 ? pal.warning : pal.alert));
        } else {
            set_text(quality_, started ? "WAITING" : "");
            set_text_color(quality_, kDim);
        }
        place(quality_, {kRingC.x, kRingC.y + 30});

        const char* msg;
        lv_color_t msg_col = kText;
        if (!started) {
            msg = "Not started: press START.";
            msg_col = kDim;
        } else if (c.saved) {
            msg = "Saved.";
            msg_col = pal.good;
        } else if (!c.active) {
            msg = session_->robot().online(3000) ? "Waiting for the robot..." : "No word from the robot.";
            msg_col = kDim;
        } else {
            msg = c.msg.empty() ? "" : c.msg.c_str();
        }
        set_text(msg_, msg);
        set_text_color(msg_, msg_col);

        // SAVE: START until started, then enabled once the robot is ready.
        const char* label = !started ? "START" : (c.saved ? "SAVED" : (save_sent_ ? "SAVING" : "SAVE"));
        set_text(save_label_, label);
        const bool enabled = !started || (c.ready && !c.saved);
        set_text_color(save_label_, enabled ? kText : kDim);
        if (enabled == lv_obj_has_state(save_, LV_STATE_DISABLED)) {
            if (enabled) {
                lv_obj_remove_state(save_, LV_STATE_DISABLED);
            } else {
                lv_obj_add_state(save_, LV_STATE_DISABLED);
            }
        }
    }

    lv_timer_t* timer_ = nullptr;
    lv_obj_t* ring_ = nullptr;
    lv_obj_t* percent_ = nullptr;
    lv_obj_t* quality_ = nullptr;
    lv_obj_t* msg_ = nullptr;
    lv_obj_t* save_ = nullptr;
    lv_obj_t* save_label_ = nullptr;
    int drawn_progress_ = 0;
    bool drawn_saved_ = false;
    bool save_sent_ = false;
};

}  // namespace

ChainPtr make_calibrate_run(board::Board& b, comms::Robot& robot, const std::string& category,
                            const comms::Mission& mission, lv_color_t accent) {
    (void)b;
    auto session = std::make_shared<CalibSession>(robot, category, mission, accent);
    return std::make_shared<WindowChain>(
        mission.name + " calibration",
        std::vector<WindowPtr>{std::make_shared<InstructionsPage>(mission.name, session),
                               std::make_shared<FeedbackPage>(mission.name + " feedback", session)});
}

}  // namespace ui
