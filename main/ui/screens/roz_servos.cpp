// Roz's SERVOS screen (see roz_sensors.h): a grid of all 16 servos, and a
// page per servo. Both run on a SensorSession that asks Roz for servo
// packets every 200 ms rather than the SENSORS screen's 500 ms.
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "esp_log.h"
#include "ui/screens/roz_page.h"
#include "ui/screens/roz_sensors.h"

namespace ui {

using namespace rozpage;

namespace {

constexpr const char* TAG = "roz";
constexpr uint32_t kServosMs = 200;

// Roz's joints by servo id (Roz/python/roz/robot.py JOINT_DEFINITIONS).
struct Joint {
    const char* name;   // as Roz names it
    const char* short_; // for a grid tile
};
constexpr Joint kJoints[RozServos::kCount] = {
    {"LF Coxa", "coxa"},   {"RF Coxa", "coxa"},   {"LF Femur", "femur"},  {"RF Femur", "femur"},
    {"LF Tibia", "tibia"}, {"RF Tibia", "tibia"}, {"LR Coxa", "coxa"},    {"RR Coxa", "coxa"},
    {"LR Femur", "femur"}, {"RR Femur", "femur"}, {"LR Tibia", "tibia"},  {"RR Tibia", "tibia"},
    {"Head Yaw", "yaw"},   {"Tail Base", "tail"}, {"Tail End", "end"},    {"Head Pitch", "pitch"},
};

// The grid: a column per leg (coxa, femur, tibia down it), then the head and tail.
constexpr const char* kColumns[4] = {"LF", "RF", "LR", "RR"};
constexpr int kGrid[4][4] = {{1, 2, 7, 8}, {3, 4, 9, 10}, {5, 6, 11, 12}, {13, 16, 14, 15}};
constexpr int32_t kTileW = 76, kTileH = 64, kGap = 6;
constexpr int32_t kGridX = 240 - (4 * kTileW + 3 * kGap) / 2, kGridY = 106;

// A servo answered if it reported a voltage (Roz sends zeros, position -1, if not).
bool answered(const RozServos& sv, int i) { return sv.has && sv.volts[i] > 0; }

std::string upper(const char* s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

ChainPtr make_servo_pages(std::shared_ptr<SensorSession> session, size_t start);

// ---- the grid: every servo's temperature, torque and whether it answered ----

class ServoGridPage : public SensorPage {
public:
    using SensorPage::SensorPage;

protected:
    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        make_title(scr, "SERVOS");
        for (int c = 0; c < 4; ++c) {
            lv_obj_t* h = make_label(scr, &lv_font_montserrat_14, kDim);
            lv_label_set_text(h, kColumns[c]);
            lv_obj_set_width(h, kTileW);
            lv_obj_set_pos(h, kGridX + c * (kTileW + kGap), kGridY - 20);
        }
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                const int id = kGrid[r][c];
                Tile& t = tiles_[id - 1];
                t.box = lv_obj_create(scr);
                lv_obj_remove_style_all(t.box);
                lv_obj_set_size(t.box, kTileW, kTileH);
                lv_obj_set_pos(t.box, kGridX + c * (kTileW + kGap), kGridY + r * (kTileH + kGap));
                lv_obj_set_style_radius(t.box, 10, 0);
                lv_obj_set_style_bg_opa(t.box, LV_OPA_COVER, 0);
                lv_obj_set_style_bg_color(t.box, kConeBg, 0);
                lv_obj_set_style_border_width(t.box, 2, 0);
                lv_obj_set_style_border_color(t.box, kConeBgEdge, 0);
                lv_obj_set_style_transform_scale(t.box, 240, LV_STATE_PRESSED);
                lv_obj_set_scrollable(t.box, false);
                lv_obj_set_clickable(t.box, true);
                lv_obj_add_event_cb(t.box, &ServoGridPage::tapped, LV_EVENT_CLICKED, this);
                lv_obj_set_user_data(t.box, reinterpret_cast<void*>(intptr_t(id)));

                char buf[16];
                std::snprintf(buf, sizeof(buf), "%d %s", id, kJoints[id - 1].short_);
                t.caption = make_label(t.box, &lv_font_montserrat_14, kDim);
                lv_label_set_text(t.caption, buf);
                lv_obj_align(t.caption, LV_ALIGN_TOP_MID, 0, 5);
                t.temp = make_label(t.box, &lv_font_montserrat_28, pal.text);
                lv_label_set_text(t.temp, "--");
                lv_obj_align(t.temp, LV_ALIGN_BOTTOM_MID, 0, -6);
            }
        }
        torque_btn_ = make_button(
            scr, "RELAX ALL", 168, 40, 392,
            [](lv_event_t* e) {
                auto* self = static_cast<ServoGridPage*>(lv_event_get_user_data(e));
                self->session().set_torque(!self->session().any_torque());
                self->refresh_page();
            },
            this, &torque_label_);
    }

    void refresh_page() override {
        const RozServos& sv = session().servos();
        for (int i = 0; i < RozServos::kCount; ++i) {
            Tile& t = tiles_[i];
            const bool ok = answered(sv, i);
            const lv_color_t col = ok ? temp_color(sv.temp[i]) : kConeBgEdge;
            const bool on = ok && sv.torque[i];
            char buf[16];
            if (ok) std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", sv.temp[i]);
            const bool none = sv.has && !ok;  // Roz asked it and it didn't answer
            const lv_font_t* font = none ? &lv_font_montserrat_20 : &lv_font_montserrat_28;
            if (lv_obj_get_style_text_font(t.temp, LV_PART_MAIN) != font) lv_obj_set_style_text_font(t.temp, font, 0);
            set_text(t.temp, ok ? buf : (none ? "none" : "--"));
            set_text_color(t.temp, ok ? palette().text : kDim);
            set_text_color(t.caption, on ? palette().text : kDim);
            set_border_color(t.box, col);
            // Filled: torque on (holding). Hollow: relaxed. As on the SENSORS Servos page.
            set_bg_color(t.box, on ? lv_color_mix(col, kConeBg, 96) : kConeBg);
        }
        lv_obj_set_state(torque_btn_, LV_STATE_DISABLED, !sv.has);
        set_text(torque_label_, session().any_torque() || !sv.has ? "RELAX ALL" : "TORQUE ON");
    }

private:
    struct Tile {
        lv_obj_t* box = nullptr;
        lv_obj_t* caption = nullptr;
        lv_obj_t* temp = nullptr;
    };

    static void tapped(lv_event_t* e) {
        auto* self = static_cast<ServoGridPage*>(lv_event_get_user_data(e));
        const int id = int(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
        ESP_LOGI(TAG, "servo %d (%s)", id, kJoints[id - 1].name);
        Navigator::get().push(make_servo_pages(self->session_ptr(), size_t(id - 1)));
    }

    std::array<Tile, RozServos::kCount> tiles_{};
    lv_obj_t* torque_btn_ = nullptr;
    lv_obj_t* torque_label_ = nullptr;
};

// ---- one servo: its position on a 300 degree dial, health, and torque ----

class ServoPage : public SensorPage {
public:
    ServoPage(int id, std::shared_ptr<SensorSession> session)
        : SensorPage(kJoints[id - 1].name, std::move(session)), id_(id) {}

protected:
    static constexpr int32_t kDialY = 218, kDialSize = 244;

    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        make_title(scr, upper(kJoints[id_ - 1].name).c_str());
        char buf[32];
        std::snprintf(buf, sizeof(buf), "servo %d of %d", id_, RozServos::kCount);
        caption_ = make_note(scr, buf, 64);

        // An AX-12 turns through 300 degrees, 0..1023: the dial leaves the
        // bottom 60 open, and fills from the centre (511) to the position.
        arc_ = lv_arc_create(scr);
        lv_obj_set_size(arc_, kDialSize, kDialSize);
        lv_obj_align(arc_, LV_ALIGN_TOP_MID, 0, kDialY - kDialSize / 2);
        lv_arc_set_bg_angles(arc_, 120, 60);
        lv_arc_set_range(arc_, 0, 1023);
        lv_arc_set_mode(arc_, LV_ARC_MODE_SYMMETRICAL);
        lv_arc_set_value(arc_, 511);
        // The knob is a dot at the position, so the centre (an empty fill) still shows.
        lv_obj_set_style_bg_color(arc_, pal.text, LV_PART_KNOB);
        lv_obj_set_style_bg_opa(arc_, LV_OPA_COVER, LV_PART_KNOB);
        lv_obj_set_style_pad_all(arc_, 2, LV_PART_KNOB);
        lv_obj_set_style_shadow_width(arc_, 0, LV_PART_KNOB);
        lv_obj_set_clickable(arc_, false);
        lv_obj_set_style_arc_width(arc_, 14, LV_PART_MAIN);
        lv_obj_set_style_arc_width(arc_, 14, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(arc_, kConeBgEdge, LV_PART_MAIN);
        lv_obj_set_style_arc_color(arc_, kRoz, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(arc_, false, LV_PART_INDICATOR);

        pos_ = make_label(scr, &lv_font_montserrat_48, pal.text);
        lv_label_set_text(pos_, "--");
        lv_obj_align(pos_, LV_ALIGN_TOP_MID, 0, kDialY - 40);
        deg_ = make_label(scr, &lv_font_montserrat_20, kDim);
        lv_label_set_text(deg_, "");
        lv_obj_align(deg_, LV_ALIGN_TOP_MID, 0, kDialY + 16);

        const char* names[3] = {"temp", "volts", "load"};
        for (int k = 0; k < 3; ++k) {
            const int32_t x = (k - 1) * 104;
            stat_[k] = make_label(scr, &lv_font_montserrat_20, pal.text);
            lv_label_set_text(stat_[k], "--");
            lv_obj_align(stat_[k], LV_ALIGN_TOP_MID, x, 320);
            lv_obj_t* n = make_label(scr, &lv_font_montserrat_14, kDim);
            lv_label_set_text(n, names[k]);
            lv_obj_align(n, LV_ALIGN_TOP_MID, x, 346);
        }

        torque_btn_ = make_button(
            scr, "RELAX", 176, 42, 382,
            [](lv_event_t* e) {
                auto* self = static_cast<ServoPage*>(lv_event_get_user_data(e));
                const RozServos& sv = self->session().servos();
                self->session().set_torque(self->id_, !sv.torque[self->id_ - 1]);
                self->refresh_page();
            },
            this, &torque_label_);
    }

    void refresh_page() override {
        const RozServos& sv = session().servos();
        const int i = id_ - 1;
        const bool ok = answered(sv, i);
        lv_obj_set_hidden(caption_, !session().fresh());  // the "waiting" note goes there
        char buf[24];
        const bool has_pos = ok && sv.has_pos && sv.pos[i] >= 0;
        if (has_pos) {
            lv_arc_set_value(arc_, sv.pos[i]);
            std::snprintf(buf, sizeof(buf), "%d", sv.pos[i]);
            set_text(pos_, buf);
            std::snprintf(buf, sizeof(buf), "%+.1f\xC2\xB0", (sv.pos[i] - 511) * 300.0 / 1024.0);
            set_text(deg_, buf);
        } else {
            lv_arc_set_value(arc_, 511);
            set_text(pos_, ok ? "?" : (sv.has ? "none" : "--"));
            set_text(deg_, ok ? "Roz sends no positions" : (sv.has ? "didn't answer" : ""));
        }
        set_text_color(pos_, has_pos ? palette().text : kDim);
        const lv_opa_t knob = has_pos ? LV_OPA_COVER : LV_OPA_TRANSP;
        if (lv_obj_get_style_bg_opa(arc_, LV_PART_KNOB) != knob) lv_obj_set_style_bg_opa(arc_, knob, LV_PART_KNOB);
        const bool on = ok && sv.torque[i];
        const lv_color_t ind = on ? kRoz : kDim;
        if (!lv_color_eq(lv_obj_get_style_arc_color(arc_, LV_PART_INDICATOR), ind))
            lv_obj_set_style_arc_color(arc_, ind, LV_PART_INDICATOR);

        if (ok) std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", sv.temp[i]);
        set_text(stat_[0], ok ? buf : "--");
        set_text_color(stat_[0], ok ? temp_color(sv.temp[i]) : kDim);
        if (ok) std::snprintf(buf, sizeof(buf), "%.1f V", sv.volts[i]);
        set_text(stat_[1], ok ? buf : "--");
        set_text_color(stat_[1], ok ? volts_color(sv.volts[i]) : kDim);
        const bool has_load = ok && sv.has_pos;
        if (has_load) std::snprintf(buf, sizeof(buf), "%d%%", std::abs(sv.load[i]));
        set_text(stat_[2], has_load ? buf : "--");
        set_text_color(stat_[2], !has_load ? kDim : (std::abs(sv.load[i]) >= 80 ? palette().warning : palette().text));

        lv_obj_set_state(torque_btn_, LV_STATE_DISABLED, !ok);
        set_text(torque_label_, on ? "RELAX" : "TORQUE ON");
    }

private:
    int id_;
    lv_obj_t* caption_ = nullptr;
    lv_obj_t* arc_ = nullptr;
    lv_obj_t* pos_ = nullptr;
    lv_obj_t* deg_ = nullptr;
    lv_obj_t* stat_[3] = {};
    lv_obj_t* torque_btn_ = nullptr;
    lv_obj_t* torque_label_ = nullptr;
};

ChainPtr make_servo_pages(std::shared_ptr<SensorSession> session, size_t start) {
    std::vector<WindowPtr> pages;
    for (int id = 1; id <= RozServos::kCount; ++id) pages.push_back(std::make_shared<ServoPage>(id, session));
    return std::make_shared<WindowChain>("ROZ servo", std::move(pages), start);
}

}  // namespace

ChainPtr make_roz_servos(board::Board& b, comms::Robot& robot) {
    auto session = std::make_shared<SensorSession>(b, robot, kServosMs);
    return std::make_shared<WindowChain>("ROZ servos",
                                         std::vector<WindowPtr>{std::make_shared<ServoGridPage>("Servos", session)});
}

}  // namespace ui
