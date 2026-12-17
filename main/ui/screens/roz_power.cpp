// Roz's POWER screen (see roz_sensors.h): the servo bus voltage and power
// source, and a button that shuts Roz's Pi down cleanly.
//
// The button asks twice: the first tap arms it for a few seconds, a second
// sends {"type":"SHUTDOWN"}. Roz ends any mission (lying down), turns torque
// off, answers {"type":"shutdown","s":N} and halts; the page then counts the
// N seconds down to "safe to switch off".
#include <cstdio>
#include <memory>
#include <string>

#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "ui/screens/roz_page.h"
#include "ui/screens/roz_sensors.h"

namespace ui {

using namespace rozpage;

namespace {

constexpr const char* TAG = "roz";
constexpr int64_t kArmedUs = 4'000'000;     // the second tap must come within this
constexpr int64_t kAnswerUs = 5'000'000;    // Roz should answer SHUTDOWN within this

class PowerOffPage : public SensorPage {
public:
    PowerOffPage(std::shared_ptr<SensorSession> session) : SensorPage("Power", std::move(session)) {
        listener_ = comms::Link::get().subscribe([this](comms::Robot& r, const cJSON* packet) {
            if (&r != &this->session().robot()) return;
            const cJSON* type = cJSON_GetObjectItemCaseSensitive(packet, "type");
            if (!cJSON_IsString(type) || std::string(type->valuestring) != "shutdown") return;
            const cJSON* s = cJSON_GetObjectItemCaseSensitive(packet, "s");
            halt_us_ = int64_t(cJSON_IsNumber(s) ? s->valuedouble : 20) * 1'000'000;
            answered_us_ = esp_timer_get_time();
            state_ = State::Halting;
            ESP_LOGI(TAG, "Roz is shutting down (%d s)", int(halt_us_ / 1'000'000));
        });
    }
    ~PowerOffPage() override { comms::Link::get().unsubscribe(listener_); }

protected:
    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        make_title(scr, "POWER");
        make_note(scr, "SERVO BUS", 100);
        volts_ = make_label(scr, &lv_font_montserrat_48, pal.text);
        lv_label_set_text(volts_, "--");
        lv_obj_align(volts_, LV_ALIGN_TOP_MID, 0, 120);
        source_ = make_label(scr, &lv_font_montserrat_20, kDim);
        lv_label_set_text(source_, "");
        lv_obj_align(source_, LV_ALIGN_TOP_MID, 0, 180);

        button_ = make_button(scr, "SHUT DOWN", 236, 56, 254, &PowerOffPage::tapped, this, &label_);
        note_ = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_obj_set_width(note_, 300);
        lv_obj_set_style_text_align(note_, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(note_, LV_LABEL_LONG_WRAP);
        lv_obj_align(note_, LV_ALIGN_TOP_MID, 0, 330);
    }

    void refresh_page() override {
        const Palette& pal = palette();
        char buf[64];
        if (s().has_volts) {
            std::snprintf(buf, sizeof(buf), "%.1f V", s().volts);
            set_text(volts_, buf);
        } else {
            set_text(volts_, "--");
        }
        set_text_color(volts_, s().has_volts && session().fresh() ? volts_color(s().volts) : kDim);
        const bool wall = s().power == "wall";
        if (s().power.empty()) {
            set_text(source_, "");
        } else {
            std::snprintf(buf, sizeof(buf), "%s %s", wall ? LV_SYMBOL_CHARGE : LV_SYMBOL_BATTERY_3, s().power.c_str());
            set_text(source_, buf);
        }

        const int64_t now = esp_timer_get_time();
        if (state_ == State::Armed && now - armed_us_ > kArmedUs) state_ = State::Idle;
        if (state_ == State::Asked && now - asked_us_ > kAnswerUs) state_ = State::NoAnswer;
        if (state_ == State::Halting && now - answered_us_ >= halt_us_) state_ = State::Off;

        const char* label = "SHUT DOWN";
        const char* note = "Turns Roz's computer off. Roz ends any mission and lies down first.";
        lv_color_t note_color = kDim;
        bool enabled = session().fresh();
        switch (state_) {
            case State::Idle:
                if (!enabled) note = "Roz isn't answering";
                break;
            case State::Armed:
                label = "TAP TO CONFIRM";
                note = "Tap again to shut Roz's Pi down";
                note_color = pal.warning;
                break;
            case State::Asked:
                label = "SHUTTING DOWN";
                note = "Asking Roz...";
                enabled = false;
                break;
            case State::Halting: {
                const int left = int((halt_us_ - (now - answered_us_) + 999'999) / 1'000'000);
                std::snprintf(buf, sizeof(buf), "The Pi is halting: safe to switch off in %d s", left);
                label = "SHUTTING DOWN";
                note = buf;
                note_color = pal.warning;
                enabled = false;
                break;
            }
            case State::Off:
                label = "PI IS OFF";
                note = "Safe to switch Roz's power off";
                note_color = pal.good;
                enabled = false;
                break;
            case State::NoAnswer:
                note = "No answer from Roz: it may not have heard";
                note_color = pal.alert;
                break;
        }
        set_text(label_, label);
        set_text(note_, note);
        set_text_color(note_, note_color);
        set_bg_color(button_, state_ == State::Armed ? pal.alert : pal.button);
        lv_obj_set_state(button_, LV_STATE_DISABLED, !enabled);
    }

    bool show_waiting() const override { return state_ != State::Halting && state_ != State::Off; }

private:
    enum class State { Idle, Armed, Asked, Halting, Off, NoAnswer };

    static void tapped(lv_event_t* e) {
        auto* self = static_cast<PowerOffPage*>(lv_event_get_user_data(e));
        const int64_t now = esp_timer_get_time();
        if (self->state_ == State::Armed) {
            ESP_LOGI(TAG, "asking Roz to shut down");
            self->session().robot().send_type("SHUTDOWN");
            self->state_ = State::Asked;
            self->asked_us_ = now;
        } else if (self->state_ == State::Idle || self->state_ == State::NoAnswer) {
            self->state_ = State::Armed;
            self->armed_us_ = now;
        }
        self->refresh_page();
    }

    int listener_ = 0;
    State state_ = State::Idle;
    int64_t armed_us_ = 0, asked_us_ = 0, answered_us_ = 0, halt_us_ = 0;
    lv_obj_t* volts_ = nullptr;
    lv_obj_t* source_ = nullptr;
    lv_obj_t* button_ = nullptr;
    lv_obj_t* label_ = nullptr;
    lv_obj_t* note_ = nullptr;
};

}  // namespace

ChainPtr make_roz_power(board::Board& b, comms::Robot& robot) {
    auto session = std::make_shared<SensorSession>(b, robot);
    return std::make_shared<WindowChain>("ROZ power",
                                         std::vector<WindowPtr>{std::make_shared<PowerOffPage>(session)});
}

}  // namespace ui
