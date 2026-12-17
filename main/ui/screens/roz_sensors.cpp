#include "ui/screens/roz_sensors.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "esp_log.h"
#include "esp_timer.h"
#include "ui/backdrop.h"
#include "ui/images/roz_pose.h"
#include "ui/images/roz_topdown.h"
#include "ui/screens/roz_draw.h"
#include "ui/theme.h"

namespace ui {

using namespace roz_draw;

namespace {

constexpr const char* TAG = "roz";
constexpr uint32_t kRefreshMs = 100;        // sensors come at 10 Hz
constexpr int64_t kFreshUs = 1'500'000;
constexpr uint32_t kRestartMs = 2000;       // resend SENSORS-START this often while nothing comes
constexpr size_t kTraceMax = 400;

const lv_color_t kServo = lv_color_hex(0x2B3238);
const lv_color_t kEdge = lv_color_hex(0x8FA3AD);
const lv_color_t kBracket = lv_color_hex(0xC9D2D7);
const lv_color_t kPlate = lv_color_hex(0x7D8A92);
const lv_color_t kShell = lv_color_hex(0xA3AEB5);
const lv_color_t kShellEdge = lv_color_hex(0x5B6870);

bool get_numbers(const cJSON* obj, const char* key, float* out, int n) {
    const cJSON* a = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) < n) return false;
    for (int i = 0; i < n; ++i) {
        const cJSON* v = cJSON_GetArrayItem(a, i);
        if (!cJSON_IsNumber(v)) return false;
        out[i] = float(v->valuedouble);
    }
    return true;
}

lv_color_t temp_color(int c) {
    const Palette& p = palette();
    return c >= 65 ? p.alert : (c >= 50 ? p.warning : p.good);
}

lv_color_t volts_color(float v) {
    const Palette& p = palette();
    return v < 10.5f ? p.alert : (v < 11.1f ? p.warning : p.good);
}

lv_obj_t* make_title(lv_obj_t* scr, const char* text, int32_t y = 36) {
    lv_obj_t* t = make_label(scr, &lv_font_montserrat_20, palette().title);
    lv_label_set_text(t, text);
    lv_obj_set_style_text_letter_space(t, 2, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, y);
    return t;
}

lv_obj_t* make_note(lv_obj_t* scr, const char* text, int32_t y) {
    lv_obj_t* l = make_label(scr, &lv_font_montserrat_14, kDim);
    lv_label_set_text(l, text);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

// A rounded button; `cb` gets `user`.
lv_obj_t* make_button(lv_obj_t* scr, const char* text, int32_t w, int32_t h, int32_t y, lv_event_cb_t cb, void* user,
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

}  // namespace

// ---------------------------------------------------------------------------
// SensorSession
// ---------------------------------------------------------------------------

SensorSession::SensorSession(board::Board& b, comms::Robot& robot) : board_(b), robot_(robot) {
    listener_ = comms::Link::get().subscribe([this](comms::Robot& r, const cJSON* packet) {
        if (&r == &robot_) on_packet(packet);
    });
    robot_.send_type("SENSORS-START");
    timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<SensorSession*>(lv_timer_get_user_data(t))->keep_alive(); },
                             kRestartMs, this);
    // Moving Roz's legs by hand while watching shouldn't blank the screen.
    Navigator::get().set_screensaver_enabled(false);
    ESP_LOGI(TAG, "sensors started");
}

SensorSession::~SensorSession() {
    lv_timer_delete(timer_);
    comms::Link::get().unsubscribe(listener_);
    robot_.send_type("SENSORS-STOP");
    Navigator::get().set_screensaver_enabled(true);
    ESP_LOGI(TAG, "sensors stopped");
}

void SensorSession::keep_alive() {
    if (!fresh()) robot_.send_type("SENSORS-START");
}

bool SensorSession::fresh() const { return s_.at_us && esp_timer_get_time() - s_.at_us < kFreshUs; }

void SensorSession::on_packet(const cJSON* packet) {
    const cJSON* type = cJSON_GetObjectItemCaseSensitive(packet, "type");
    if (!cJSON_IsString(type)) return;
    const std::string kind = type->valuestring;
    if (kind == "sensors") {
        float v[7];
        if (get_numbers(packet, "rng", v, 5)) {
            s_.has_ranges = true;
            std::copy(v, v + 5, s_.rng.begin());
            for (int i = 0; i < 5; ++i) hist_[i][hist_next_] = v[i];
            hist_next_ = (hist_next_ + 1) % kHistory;
            hist_len_ = std::min(hist_len_ + 1, kHistory);
            ++hist_count_;
            s_.raw = s_.rng;
            if (get_numbers(packet, "raw", v, 5)) std::copy(v, v + 5, s_.raw.begin());
        }
        if (get_numbers(packet, "imu", v, 3)) {
            s_.has_imu = true;
            s_.pitch = v[0];
            s_.roll = v[1];
            s_.yaw = v[2];
        }
        if (get_numbers(packet, "flow", v, 2)) {
            s_.has_flow = true;
            s_.flow_dx = v[0];
            s_.flow_dy = v[1];
            flow_x_ += v[0];
            flow_y_ += v[1];
            flow_total_ += std::hypot(v[0], v[1]);
            if (trace_.empty() || std::hypot(flow_x_ - trace_.back().x, flow_y_ - trace_.back().y) >= 2) {
                trace_.push_back({flow_x_, flow_y_});
                if (trace_.size() > kTraceMax) trace_.erase(trace_.begin(), trace_.begin() + kTraceMax / 4);
            }
        }
        if (get_numbers(packet, "pose", v, 7)) {
            s_.has_pose = true;
            for (int i = 0; i < 7; ++i) s_.pose[i] = int(std::lround(v[i]));
        }
        const cJSON* rv = cJSON_GetObjectItemCaseSensitive(packet, "rv");
        if (cJSON_IsNumber(rv)) {
            s_.has_volts = true;
            s_.volts = float(rv->valuedouble);
        }
        const cJSON* ps = cJSON_GetObjectItemCaseSensitive(packet, "ps");
        if (cJSON_IsString(ps)) s_.power = ps->valuestring;
        const cJSON* btn = cJSON_GetObjectItemCaseSensitive(packet, "btn");
        if (cJSON_IsNumber(btn) || cJSON_IsBool(btn)) {
            s_.has_button = true;
            s_.button = cJSON_IsTrue(btn) || (cJSON_IsNumber(btn) && btn->valueint != 0);
        }
        s_.at_us = esp_timer_get_time();
    } else if (kind == "servos") {
        float t[RozServos::kCount], v[RozServos::kCount], q[RozServos::kCount];
        if (get_numbers(packet, "t", t, RozServos::kCount)) {
            servos_.has = true;
            for (int i = 0; i < RozServos::kCount; ++i) servos_.temp[i] = int(std::lround(t[i]));
        }
        if (get_numbers(packet, "v", v, RozServos::kCount)) {
            for (int i = 0; i < RozServos::kCount; ++i) servos_.volts[i] = v[i] / 10.0f;
        }
        if (get_numbers(packet, "q", q, RozServos::kCount)) {
            for (int i = 0; i < RozServos::kCount; ++i) servos_.torque[i] = q[i] != 0;
        }
        servos_.at_us = esp_timer_get_time();
    }
}

std::vector<float> SensorSession::history(int i) const {
    std::vector<float> out;
    out.reserve(hist_len_);
    for (int k = 0; k < hist_len_; ++k) out.push_back(hist_[i][(hist_next_ - hist_len_ + k + kHistory) % kHistory]);
    return out;
}

void SensorSession::clear_flow() {
    trace_.clear();
    flow_x_ = flow_y_ = flow_total_ = 0;
}

bool SensorSession::any_torque() const {
    return std::any_of(servos_.torque.begin(), servos_.torque.end(), [](bool on) { return on; });
}

void SensorSession::set_torque(bool on) {
    cJSON* extra = cJSON_CreateObject();
    cJSON_AddBoolToObject(extra, "on", on);
    robot_.send_type("TORQUE", extra);
    servos_.torque.fill(on);
}

namespace {

// ---------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------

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
        lv_obj_align(waiting_, LV_ALIGN_TOP_MID, 0, 62);
    }

    SensorSession& session() { return *session_; }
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
        lv_obj_set_hidden(waiting_, session_->fresh());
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

// ---- 1. ranges: the five cones, averaged fill, latest reading as a line ----

class RangesPage : public SensorPage {
public:
    using SensorPage::SensorPage;

protected:
    static constexpr int32_t kHeadX = kC, kHeadY = 236;

    // The cones' box: every cone at full range (as on the radar page).
    static constexpr lv_area_t kCones = {98, kHeadY - 142, 382, kHeadY + 44};

    void build_page(lv_obj_t* scr) override {
        // The cones' backgrounds and obstacle lines never change: baked.
        backdrop::bake(scr, kRoz, [](const Painter& p) {
            for (int i = 0; i < 5; ++i) {
                const float a = float(roz_topdown_geom::kSensors[i].angle);
                p.wedge(origin(i), a, kConeHalf, kConeMax, kConeBg);
            }
            for (int i = 0; i < 5; ++i) {
                const float a = float(roz_topdown_geom::kSensors[i].angle);
                p.dashed_arc(origin(i), int32_t(kObstacleMm / kRangeMaxMm * kConeMax), a - kConeHalf, a + kConeHalf,
                             3, palette().alert, LV_OPA_60);
            }
        });
        canvas_ = make_canvas(scr, &RangesPage::draw_cb, this);
        lv_obj_t* img = lv_image_create(scr);
        lv_image_set_src(img, &roz_topdown);
        lv_obj_set_pos(img, kHeadX - roz_topdown_geom::kAnchorX, kHeadY - roz_topdown_geom::kAnchorY);
        make_title(scr, "RANGES");
        for (int i = 0; i < 5; ++i) {
            values_[i] = make_label(scr, &lv_font_montserrat_20, kText);
            raws_[i] = make_label(scr, &lv_font_montserrat_14, kDim);
        }
        make_note(scr, "mm, averaged over 5 readings", 400);
        make_note(scr, "bright line = latest reading", 422);
        drawn_.clear();
    }

    void refresh_page() override {
        char buf[16];
        std::vector<int32_t> sig = {s().has_ranges};
        for (int i = 0; i < 5; ++i) {
            lv_obj_set_hidden(values_[i], !s().has_ranges);
            lv_obj_set_hidden(raws_[i], !s().has_ranges);
            if (!s().has_ranges) continue;
            const float mm = s().rng[i];
            const auto& sn = roz_topdown_geom::kSensors[i];
            if (mm >= kRangeMaxMm) {
                set_text(values_[i], "clear");
            } else {
                std::snprintf(buf, sizeof(buf), "%d", int(std::lround(mm)));
                set_text(values_[i], buf);
            }
            set_text_color(values_[i], range_color(mm));
            std::snprintf(buf, sizeof(buf), "raw %d", int(std::lround(s().raw[i])));
            set_text(raws_[i], buf);
            float r = std::min(mm / kRangeMaxMm * kConeMax, kConeMax) + 24;
            if (sn.angle == 90 || sn.angle == -90) r = std::max(r, 80.0f);
            const lv_point_t c = polar(origin(i), float(sn.angle), r);
            place(values_[i], {c.x, c.y - 8});
            place(raws_[i], {c.x, c.y + 11});
            sig.push_back(int32_t(std::lround(cone_px(mm))));
            sig.push_back(int32_t(std::lround(cone_px(s().raw[i]))));
            sig.push_back(int32_t(lv_color_to_u32(range_color(mm))));
        }
        if (changed(drawn_, std::move(sig))) invalidate_rect(canvas_, kCones);
    }

private:
    static float cone_px(float mm) { return std::min(mm, kRangeMaxMm) / kRangeMaxMm * kConeMax; }

    static lv_point_t origin(int i) {
        const auto& sn = roz_topdown_geom::kSensors[i];
        return {kHeadX + int32_t(std::lround(sn.dx)), kHeadY + int32_t(std::lround(sn.dy))};
    }

    static void draw_cb(lv_event_t* e) { static_cast<RangesPage*>(lv_event_get_user_data(e))->draw(painter_for(e)); }

    void draw(const Painter& p) {
        if (!s().has_ranges) return;
        for (int i = 0; i < 5; ++i) {
            const float a = float(roz_topdown_geom::kSensors[i].angle);
            const float mm = s().rng[i];
            const float r = cone_px(mm);
            const lv_color_t col = range_color(mm);
            p.wedge(origin(i), a, kConeHalf, r, mix(kConeBg, col, 0.5f));  // 50% over the cone
            p.wedge_outline(origin(i), a, kConeHalf, r, col, 2);
            p.arc(origin(i), int32_t(cone_px(s().raw[i])) + 1, 3, a - kConeHalf, a + kConeHalf, kText);
        }
    }

    std::vector<int32_t> drawn_;
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* values_[5] = {};
    lv_obj_t* raws_[5] = {};
};

// ---- 2. range history: a 10 s strip chart for each sensor ----

class HistoryPage : public SensorPage {
public:
    using SensorPage::SensorPage;

protected:
    static constexpr int32_t kX0 = 112, kX1 = 350, kTop = 92, kRow = 62, kH = 44;
    static constexpr const char* kNames[5] = {"F", "FL", "FR", "L", "R"};

    void build_page(lv_obj_t* scr) override {
        // The panels and their obstacle lines never change: baked.
        backdrop::bake(scr, kRoz, [](const Painter& p) {
            for (int i = 0; i < 5; ++i) {
                const int32_t y = kTop + i * kRow;
                lv_draw_rect_dsc_t d;
                lv_draw_rect_dsc_init(&d);
                d.bg_color = kConeBg;
                d.radius = 4;
                const lv_area_t area = {kX0, y, kX1, y + kH};
                lv_draw_rect(p.layer, &d, &area);
                const int32_t thr = y + kH - int32_t(kObstacleMm / kRangeMaxMm * kH);
                for (int32_t x = kX0; x < kX1; x += 6) {
                    p.line({x, thr}, {std::min(x + 3, kX1), thr}, palette().alert, 1, LV_OPA_60);
                }
            }
        });
        canvas_ = make_canvas(scr, &HistoryPage::draw_cb, this);
        make_title(scr, "RANGE HISTORY");
        for (int i = 0; i < 5; ++i) {
            const int32_t y = kTop + i * kRow;
            lv_obj_t* n = make_label(scr, &lv_font_montserrat_20, palette().label);
            lv_label_set_text(n, kNames[i]);
            lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_RIGHT, 0);
            lv_obj_set_width(n, 50);
            lv_obj_set_pos(n, kX0 - 58, y + 10);
            values_[i] = make_label(scr, &lv_font_montserrat_20, kText);
            lv_obj_set_style_text_align(values_[i], LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_set_pos(values_[i], kX1 + 8, y);
            spans_[i] = make_label(scr, &lv_font_montserrat_14, kDim);
            lv_obj_set_style_text_align(spans_[i], LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_set_pos(spans_[i], kX1 + 8, y + 24);
        }
        make_note(scr, "last 10 s \xE2\x80\xA2 min-max under each", 410);
        drawn_.clear();
    }

    void refresh_page() override {
        char buf[24];
        for (int i = 0; i < 5; ++i) {
            const auto h = session().history(i);
            if (h.empty()) {
                set_text(values_[i], "--");
                set_text(spans_[i], "");
                continue;
            }
            const float now = h.back();
            if (now >= kRangeMaxMm) {
                set_text(values_[i], "clear");
            } else {
                std::snprintf(buf, sizeof(buf), "%d", int(std::lround(now)));
                set_text(values_[i], buf);
            }
            set_text_color(values_[i], range_color(now));
            const auto [lo, hi] = std::minmax_element(h.begin(), h.end());
            std::snprintf(buf, sizeof(buf), "%d-%d", int(std::lround(*lo)), int(std::lround(*hi)));
            set_text(spans_[i], buf);
        }
        // Each new reading moves every trace: redraw the panels.
        if (changed(drawn_, {int32_t(session().history_count())})) {
            for (int i = 0; i < 5; ++i) {
                const int32_t y = kTop + i * kRow;
                invalidate_rect(canvas_, {kX0, y - 1, kX1, y + kH + 1});
            }
        }
    }

private:
    static void draw_cb(lv_event_t* e) { static_cast<HistoryPage*>(lv_event_get_user_data(e))->draw(painter_for(e)); }

    void draw(const Painter& p) {
        for (int i = 0; i < 5; ++i) {
            const int32_t y = kTop + i * kRow;
            const auto h = session().history(i);
            if (h.size() < 2) continue;
            const lv_color_t col = range_color(h.back());
            const auto yof = [&](float mm) { return y + kH - int32_t(std::min(mm, kRangeMaxMm) / kRangeMaxMm * kH); };
            // Newest at the right edge; a full history spans the panel.
            const float step = float(kX1 - kX0) / (SensorSession::kHistory - 1);
            const float x0 = kX1 - step * float(h.size() - 1);
            std::vector<lv_point_t> pts(h.size());
            for (size_t k = 0; k < h.size(); ++k) pts[k] = {int32_t(x0 + step * float(k)), yof(h[k])};
            p.polyline(pts, col, 2);
        }
    }

    std::vector<int32_t> drawn_;
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* values_[5] = {};
    lv_obj_t* spans_[5] = {};
};

// ---- 3. IMU: attitude disc, yaw on the ring, (disabled) calibrate ----

class ImuPage : public SensorPage {
public:
    using SensorPage::SensorPage;

protected:
    static constexpr lv_point_t kDisc = {kC, 230};
    static constexpr int32_t kR = 92;

    void build_page(lv_obj_t* scr) override {
        // The yaw ring's band and the index never move: baked.
        backdrop::bake(scr, kRoz, [](const Painter& p) {
            p.ring({kC, kC}, 226 + 12, 24, kRing);
            p.triangle({kC, 28}, {kC - 8, 40}, {kC + 8, 40}, palette().title);
        });
        canvas_ = make_canvas(scr, &ImuPage::draw_cb, this);
        make_title(scr, "IMU", 44);
        yaw_ = make_label(scr, &lv_font_montserrat_28, kText);
        lv_obj_align(yaw_, LV_ALIGN_TOP_MID, 14, 70);
        yaw_tag_ = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_label_set_text(yaw_tag_, "YAW");
        pitch_ = make_value(scr, "PITCH", 96, 222);
        roll_ = make_value(scr, "ROLL", 384, 222);
        // Calibration needs the BNO085 (the new head); the old head's IMU
        // has no proper procedure, so the button is there but off.
        lv_obj_t* cal = make_button(scr, "CALIBRATE", 180, 44, 338, nullptr, nullptr);
        lv_obj_add_state(cal, LV_STATE_DISABLED);
        make_note(scr, "needs the BNO085 head", 392);
        ring_drawn_.clear();
        disc_drawn_.clear();
    }

    void refresh_page() override {
        char buf[16];
        if (s().has_imu) {
            std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", int(std::lround(wrap360(s().yaw))) % 360);
            set_text(yaw_, buf);
            std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", int(std::lround(s().pitch)));
            set_text(pitch_, buf);
            std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", int(std::lround(s().roll)));
            set_text(roll_, buf);
        } else {
            set_text(yaw_, "--");
            set_text(pitch_, "--");
            set_text(roll_, "--");
        }
        lv_obj_update_layout(yaw_);
        lv_obj_align_to(yaw_tag_, yaw_, LV_ALIGN_OUT_LEFT_BOTTOM, -8, -5);
        // The ring's ticks and marks when the yaw moves a degree; the disc
        // when pitch or roll moves a tenth.
        const bool imu = s().has_imu;
        if (changed(ring_drawn_, {imu ? int32_t(std::lround(wrap360(s().yaw))) % 360 : -1})) {
            invalidate_ring(canvas_, {kC, kC}, 188, 240);
        }
        if (changed(disc_drawn_, {imu ? int32_t(std::lround(s().pitch * 10)) : INT32_MIN,
                                  imu ? int32_t(std::lround(s().roll * 10)) : INT32_MIN})) {
            invalidate_rect(canvas_, {kDisc.x - kR - 9, kDisc.y - kR - 9, kDisc.x + kR + 9, kDisc.y + kR + 9});
        }
    }

private:
    lv_obj_t* make_value(lv_obj_t* scr, const char* name, int32_t x, int32_t y) {
        lv_obj_t* n = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_label_set_text(n, name);
        place(n, {x, y - 12});
        lv_obj_t* v = make_label(scr, &lv_font_montserrat_20, kText);
        lv_obj_set_width(v, 90);
        lv_obj_set_pos(v, x - 45, y + 2);
        return v;
    }

    static void draw_cb(lv_event_t* e) { static_cast<ImuPage*>(lv_event_get_user_data(e))->draw(painter_for(e)); }

    void draw(const Painter& p) {
        const Palette& pal = palette();
        const lv_point_t c = {kC, kC};
        const float h = s().has_imu ? s().yaw : 0;
        // Yaw ring (its band is baked): the dial turns so Roz's yaw is under
        // the index at the top.
        for (int d = 0; d < 360; d += 10) {
            const float a = float(d) - h;
            const bool major = d % 30 == 0;
            p.line(polar(c, a, 236), polar(c, a, major ? 224 : 230), major ? kTickMajor : kTickMinor, major ? 2 : 1);
        }
        static const char* kMarks[] = {"0", "90", "180", "270"};
        for (int i = 0; i < 4; ++i) {
            const float a = wrap360(float(i * 90) - h);
            if (a < 30 || a > 330) continue;  // keep clear of the title
            p.text(polar(c, a, 203), kMarks[i], &lv_font_montserrat_14, i == 0 ? pal.alert : kTickMajor);
        }
        draw_attitude(p, kDisc, kR, s().has_imu ? s().pitch : 0, s().has_imu ? s().roll : 0);
    }

    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* yaw_ = nullptr;
    lv_obj_t* yaw_tag_ = nullptr;
    lv_obj_t* pitch_ = nullptr;
    lv_obj_t* roll_ = nullptr;
    std::vector<int32_t> ring_drawn_, disc_drawn_;
};

// ---- 4. flow: the added-up flow as a trace, this reading as an arrow ----

class FlowPage : public SensorPage {
public:
    using SensorPage::SensorPage;
    bool owns_edge_presses() const override { return true; }  // a swipe mustn't also clear

protected:
    static constexpr lv_point_t kO = {kC, 236};
    static constexpr float kRadius = 150;   // the trace is scaled to fit inside this

    void build_page(lv_obj_t* scr) override {
        // The rings and axes never change: baked.
        backdrop::bake(scr, kRoz, [](const Painter& p) {
            for (int r = 50; r <= 150; r += 50) p.ring(kO, r + 1, 2, kRing);
            p.line({kO.x - 160, kO.y}, {kO.x + 160, kO.y}, kRing, 2);
            p.line({kO.x, kO.y - 160}, {kO.x, kO.y + 160}, kRing, 2);
            p.square(kO, 5, kText, 2);
        });
        canvas_ = make_canvas(scr, &FlowPage::draw_cb, this);
        drawn_.clear();
        make_title(scr, "FLOW");
        lv_obj_set_clickable(scr, true);
        lv_obj_add_event_cb(
            scr,
            [](lv_event_t* e) {
                auto* self = static_cast<FlowPage*>(lv_event_get_user_data(e));
                self->session().clear_flow();
                self->refresh();
            },
            LV_EVENT_CLICKED, this);
        static const char* kNames[] = {"dX", "dY", "TOTAL"};
        for (int i = 0; i < 3; ++i) {
            lv_obj_t* n = make_label(scr, &lv_font_montserrat_14, kDim);
            lv_label_set_text(n, kNames[i]);
            place(n, {141 + i * 99, 374});
            values_[i] = make_label(scr, &lv_font_montserrat_20, i < 2 ? palette().title : palette().label);
            lv_obj_set_width(values_[i], 90);
            lv_obj_set_pos(values_[i], 96 + i * 99, 384);
        }
        make_note(scr, "push Roz by hand \xE2\x80\xA2 tap to clear", 418);
    }

    void refresh_page() override {
        char buf[16];
        if (s().has_flow) {
            std::snprintf(buf, sizeof(buf), "%+d", int(std::lround(s().flow_dx)));
            set_text(values_[0], buf);
            std::snprintf(buf, sizeof(buf), "%+d", int(std::lround(s().flow_dy)));
            set_text(values_[1], buf);
            const float t = session().flow_total();
            if (t < 1000) {
                std::snprintf(buf, sizeof(buf), "%d", int(std::lround(t)));
            } else {
                std::snprintf(buf, sizeof(buf), "%.1fk", t / 1000);
            }
            set_text(values_[2], buf);
        } else {
            for (auto* v : values_) set_text(v, "--");
        }
        // The trace stays inside kRadius; the arrow can reach past it.
        const auto& tr = session().flow_trace();
        const Trace now = trace();
        const lv_point_t tip = now.tip;
        if (changed(drawn_, {int32_t(tr.size()), now.end.x, now.end.y, tip.x, tip.y, int32_t(now.k * 1000),
                             s().has_flow})) {
            lv_area_t a = {kO.x - 160, kO.y - 160, kO.x + 160, kO.y + 160};
            for (const lv_point_t q : {tip, last_tip_}) {
                a.x1 = std::min(a.x1, q.x - 12), a.y1 = std::min(a.y1, q.y - 12);
                a.x2 = std::max(a.x2, q.x + 12), a.y2 = std::max(a.y2, q.y + 12);
            }
            invalidate_rect(canvas_, a);
            last_tip_ = tip;
        }
    }

private:
    struct Trace {
        float k;          // scale: the trace fits inside kRadius (never scaled up)
        lv_point_t end;   // where the trace ends, on screen
        lv_point_t tip;   // the arrow's tip (this reading's motion, 2 px per count)
    };

    Trace trace() {
        const auto& tr = session().flow_trace();
        float far = 1;
        for (const auto& q : tr) far = std::max(far, std::hypot(q.x, q.y));
        const float k = std::min(1.0f, kRadius / far);
        const lv_point_t end = tr.empty() ? kO : at(tr.back().x, tr.back().y, k);
        const lv_point_t tip = {end.x + int32_t(std::lround(s().flow_dx * 2)),
                                end.y - int32_t(std::lround(s().flow_dy * 2))};
        return {k, end, tip};
    }

    // Sensor x to the right, y up.
    static lv_point_t at(float x, float y, float k) {
        return {kO.x + int32_t(std::lround(x * k)), kO.y - int32_t(std::lround(y * k))};
    }

    static void draw_cb(lv_event_t* e) { static_cast<FlowPage*>(lv_event_get_user_data(e))->draw(painter_for(e)); }

    void draw(const Painter& p) {
        const Palette& pal = palette();
        const Trace t = trace();
        std::vector<lv_point_t> pts = {kO};
        for (const auto& q : session().flow_trace()) pts.push_back(at(q.x, q.y, t.k));
        p.polyline(pts, pal.label, 3);
        const lv_point_t prev = pts.back();
        if (!s().has_flow) return;
        const float dx = s().flow_dx, dy = s().flow_dy;
        if (std::hypot(dx, dy) >= 1) {
            p.line(prev, t.tip, pal.title, 4);
            const float ang = std::atan2(dx, dy) / kDegToRad;  // 0 = up, clockwise
            p.triangle(polar(t.tip, ang, 8), polar(t.tip, ang + 140, 9), polar(t.tip, ang - 140, 9), pal.title);
        }
        p.disc(prev, 5, pal.title);
    }

    std::vector<int32_t> drawn_;
    lv_point_t last_tip_ = kO;
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* values_[3] = {};
};

// ---- 5. power and button ----

class PowerPage : public SensorPage {
public:
    using SensorPage::SensorPage;

protected:
    static constexpr lv_point_t kG = {kC, 200};
    static constexpr int32_t kR = 120;
    static constexpr float kMin = 9.0f, kMax = 12.6f, kCutoff = 9.6f, kLow = 10.5f;
    static constexpr lv_point_t kLamp = {kC, 352};

    static float angle(float v) { return -120 + (std::clamp(v, kMin, kMax) - kMin) / (kMax - kMin) * 240; }

    void build_page(lv_obj_t* scr) override {
        // The gauge's scale and zones and the lamp's rim never change: baked.
        backdrop::bake(scr, kRoz, [](const Painter& p) {
            const Palette& pal = palette();
            p.arc(kG, kR + 9, 18, -120, 120, kRing, LV_OPA_COVER, true);
            p.arc(kG, kR + 9, 18, -120, angle(kCutoff), pal.alert, LV_OPA_50);
            p.arc(kG, kR + 9, 18, angle(kCutoff), angle(kLow), pal.warning, LV_OPA_40);
            p.disc(kLamp, 30, kConeBg, LV_OPA_COVER, 3, pal.button);
        });
        canvas_ = make_canvas(scr, &PowerPage::draw_cb, this);
        drawn_.clear();
        make_title(scr, "POWER");
        lv_obj_t* n = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_label_set_text(n, "SERVO BUS");
        lv_obj_align(n, LV_ALIGN_TOP_MID, 0, kG.y - 70);
        volts_ = make_label(scr, &lv_font_montserrat_40, kText);
        lv_obj_align(volts_, LV_ALIGN_TOP_MID, 0, kG.y - 50);
        source_icon_ = make_label(scr, &lv_font_montserrat_28, kText);
        lv_obj_align(source_icon_, LV_ALIGN_TOP_MID, 0, kG.y + 12);
        source_ = make_label(scr, &lv_font_montserrat_20, kText);
        lv_obj_align(source_, LV_ALIGN_TOP_MID, 0, kG.y + 48);
        for (int v = 9; v <= 12; ++v) {
            lv_obj_t* t = make_label(scr, &lv_font_montserrat_14, kDim);
            lv_label_set_text_fmt(t, "%d", v);
            place(t, polar(kG, angle(float(v)), kR - 28));
        }
        lv_obj_t* b = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_label_set_text(b, "BUTTON");
        lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_pos(b, 290, 334);
        button_ = make_label(scr, &lv_font_montserrat_20, kText);
        lv_obj_set_style_text_align(button_, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_pos(button_, 290, 352);
        make_note(scr, "min 9.6 V: Roz ends the mission below it", 404);
    }

    void refresh_page() override {
        const Palette& pal = palette();
        char buf[16];
        if (s().has_volts) {
            std::snprintf(buf, sizeof(buf), "%.1f V", s().volts);
            set_text(volts_, buf);
        } else {
            set_text(volts_, "--");
        }
        const bool wall = s().power == "wall";
        set_text(source_icon_, s().power.empty() ? "" : (wall ? LV_SYMBOL_CHARGE : LV_SYMBOL_BATTERY_3));
        set_text_color(source_icon_, wall ? pal.title : pal.good);
        set_text(source_, s().power.empty() ? "--" : s().power.c_str());
        set_text(button_, !s().has_button ? "--" : (s().button ? "PRESSED" : "released"));
        set_text_color(button_, s().button ? pal.title : kText);
        const bool on = s().has_volts && s().volts > kMin;
        if (changed(gauge_drawn_, {on ? int32_t(std::lround(angle(s().volts))) : INT32_MIN,
                                   on ? int32_t(lv_color_to_u32(volts_color(s().volts))) : 0})) {
            invalidate_rect(canvas_, {kG.x - kR - 12, kG.y - kR - 12, kG.x + kR + 12, kG.y + kR / 2 + 20});
        }
        if (changed(drawn_, {s().has_button && s().button})) {
            invalidate_rect(canvas_, {kLamp.x - 19, kLamp.y - 19, kLamp.x + 19, kLamp.y + 19});
        }
    }

private:
    static void draw_cb(lv_event_t* e) { static_cast<PowerPage*>(lv_event_get_user_data(e))->draw(painter_for(e)); }

    void draw(const Painter& p) {
        const Palette& pal = palette();
        if (s().has_volts && s().volts > kMin) {
            p.arc(kG, kR + 9, 18, -120, angle(s().volts), volts_color(s().volts), LV_OPA_COVER, true);
        }
        p.disc(kLamp, 18, s().has_button && s().button ? pal.title : kRing);
    }

    std::vector<int32_t> drawn_, gauge_drawn_;
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* volts_ = nullptr;
    lv_obj_t* source_icon_ = nullptr;
    lv_obj_t* source_ = nullptr;
    lv_obj_t* button_ = nullptr;
};

// ---- 6. servos: Roz in his real pose, temperatures, torque ----
//
// Seen from above only 7 servos matter: each leg swings about its coxa pivot,
// the head turns about the neck's base with Head Yaw, and the tail bends at
// Tail Base and Tail End. Pivots and signs as Roz's log viewer
// (viewer/timeline.html, rozPose/drawRoz); the head and tail signs are its
// guesses.

struct Vec {
    float x, y;  // body frame mm: x forward, y right
};

Vec lerp(Vec a, Vec b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }

// Rotate q about o by deg (positive = clockwise from above, toward the right).
Vec turn(Vec q, Vec o, float deg) {
    const float t = deg * kDegToRad, c = std::cos(t), s = std::sin(t);
    return {o.x + (q.x - o.x) * c - (q.y - o.y) * s, o.y + (q.x - o.x) * s + (q.y - o.y) * c};
}

struct Coxa {
    int neutral, sign, x_sign, y_sign;
    Vec pivot;
};
// LF, RF, LR, RR (robot.py JOINT_DEFINITIONS, LEG_DEFINITIONS).
constexpr Coxa kCoxa[4] = {{673, -1, 1, -1, {84, -49}}, {350, 1, 1, 1, {84, 49}},
                           {350, 1, -1, -1, {-84, -49}}, {673, -1, -1, 1, {-84, 49}}};
constexpr float kUnitsPerRad = 180.0f / float(M_PI) * 1023.0f / 300.0f;
constexpr float kDegPerUnit = 300.0f / 1024.0f;
constexpr float kReach = 107.7f;            // hip to the foot at rest, from above
constexpr Vec kNeck = {roz_pose_geom::kNeckPivotMm, 0};
constexpr Vec kTailBase = {-123, 0};

struct Pose {
    Vec hip[4], foot[4];
    float head_yaw = 0;                     // degrees, + = right
    Vec tail_joint, tail_tip;
};

Pose pose_from(const RozSensors& s) {
    Pose p;
    for (int i = 0; i < 4; ++i) {
        const Coxa& c = kCoxa[i];
        const float a = s.has_pose ? float(c.sign) * float(s.pose[i] - c.neutral) / kUnitsPerRad
                                   : std::atan2(40.0f, 100.0f);  // the foot at rest
        p.hip[i] = c.pivot;
        p.foot[i] = {c.pivot.x + kReach * float(c.x_sign) * std::sin(a),
                     c.pivot.y + kReach * float(c.y_sign) * std::cos(a)};
    }
    const int yaw = s.has_pose ? s.pose[4] : 511, base = s.has_pose ? s.pose[5] : 511,
              end = s.has_pose ? s.pose[6] : 511;
    p.head_yaw = -float(yaw - 511) * kDegPerUnit;
    const float b1 = float(base - 511) * kDegPerUnit, b2 = float(end - 511) * kDegPerUnit;
    p.tail_joint = turn({-188, 0}, kTailBase, -b1);  // the tail points back: a right bend is -angle
    p.tail_tip = turn({p.tail_joint.x - 134, p.tail_joint.y}, p.tail_joint, -(b1 + b2));
    return p;
}

// Body-frame bounding box of the posed Roz, as its centre.
Vec bbox_centre(const Pose& p) {
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    const auto add = [&](Vec v, float pad) {
        x0 = std::min(x0, v.x - pad), x1 = std::max(x1, v.x + pad);
        y0 = std::min(y0, v.y - pad), y1 = std::max(y1, v.y + pad);
    };
    // The head's outline, roughly: the nose and the two rear lobes, turned.
    static constexpr Vec kHead[] = {{335, -26}, {335, 26}, {247, -74}, {247, 74}, {211, -55}, {211, 55}};
    for (Vec v : kHead) add(turn(v, kNeck, p.head_yaw), 0);
    for (Vec v : {Vec{35, -104}, Vec{35, 104}, Vec{-40, -104}, Vec{-40, 104}}) add(v, 0);  // the capsule
    for (int i = 0; i < 4; ++i) add(p.foot[i], 15);
    add(p.tail_tip, 15);
    return {(x0 + x1) / 2, (y0 + y1) / 2};
}

class ServosPage : public SensorPage {
public:
    using SensorPage::SensorPage;

protected:
    static constexpr float kS = roz_pose_geom::kPxPerMm;
    static constexpr float kAreaTop = 64, kAreaBottom = 350;  // between the title and the legend
    // The drawn objects cover just Roz's area, so redrawing at 10 Hz stays cheap.
    static constexpr lv_area_t kRegion = {84, 50, 396, 362};

    lv_obj_t* make_region_canvas(lv_obj_t* scr, lv_event_cb_t cb) {
        lv_obj_t* o = make_canvas(scr, cb, this);
        lv_obj_set_pos(o, kRegion.x1, kRegion.y1);
        lv_obj_set_size(o, kRegion.x2 - kRegion.x1, kRegion.y2 - kRegion.y1);
        return o;
    }
    // A Painter that takes screen coordinates on a region canvas.
    static Painter on_screen(Painter p) { return {p.layer, {p.o.x - kRegion.x1, p.o.y - kRegion.y1}}; }

    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        legs_ = make_region_canvas(scr, &ServosPage::draw_legs_cb);
        core_ = lv_image_create(scr);
        lv_image_set_src(core_, &roz_pose_core);
        head_ = lv_image_create(scr);
        lv_image_set_src(head_, &roz_pose_head);
        lv_image_set_pivot(head_, int32_t(std::lround(roz_pose_geom::kHeadPivotX)),
                           int32_t(std::lround(roz_pose_geom::kHeadPivotY)));
        lv_image_set_antialias(head_, true);
        dots_ = make_region_canvas(scr, &ServosPage::draw_dots_cb);
        make_title(scr, "SERVOS");

        static const char* kLegs[] = {"LF", "RF", "LR", "RR"};
        static const char* kJoints[] = {"coxa", "femur", "tibia"};
        static constexpr lv_point_t kCard[] = {{42, 118}, {338, 118}, {42, 268}, {338, 268}};
        for (int i = 0; i < 4; ++i) {
            lv_obj_t* n = make_label(scr, &lv_font_montserrat_20, pal.label);
            lv_label_set_text(n, kLegs[i]);
            lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_set_pos(n, kCard[i].x, kCard[i].y);
            for (int j = 0; j < 3; ++j) {
                const int32_t y = kCard[i].y + 26 + j * 19;
                lv_obj_t* jn = make_label(scr, &lv_font_montserrat_14, kDim);
                lv_label_set_text(jn, kJoints[j]);
                lv_obj_set_style_text_align(jn, LV_TEXT_ALIGN_LEFT, 0);
                lv_obj_set_pos(jn, kCard[i].x, y);
                lv_obj_t* v = make_label(scr, &lv_font_montserrat_14, kText);
                lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
                lv_obj_set_width(v, 50);
                lv_obj_set_pos(v, kCard[i].x + 50, y);
                temps_[kLegIds[i][j] - 1] = v;
            }
        }
        head_label_ = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_label_set_recolor(head_label_, true);
        lv_obj_set_style_text_align(head_label_, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_pos(head_label_, 300, 70);
        tail_label_ = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_label_set_recolor(tail_label_, true);
        lv_obj_set_style_text_align(tail_label_, LV_TEXT_ALIGN_LEFT, 0);

        // Legend: filled = torque on, hollow = relaxed.
        for (int i = 0; i < 2; ++i) {
            lv_obj_t* d = lv_obj_create(scr);
            lv_obj_remove_style_all(d);
            lv_obj_set_size(d, 11, 11);
            lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_border_width(d, 2, 0);
            lv_obj_set_style_border_color(d, pal.good, 0);
            lv_obj_set_style_bg_color(d, i == 0 ? pal.good : kConeBg, 0);
            lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
            lv_obj_set_pos(d, i == 0 ? 152 : 258, 359);
            lv_obj_t* t = make_label(scr, &lv_font_montserrat_14, kDim);
            lv_label_set_text(t, i == 0 ? "torque on" : "relaxed");
            lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_set_pos(t, i == 0 ? 168 : 274, 355);
        }
        torque_btn_ = make_button(
            scr, "RELAX ALL", 150, 38, 382,
            [](lv_event_t* e) {
                auto* self = static_cast<ServosPage*>(lv_event_get_user_data(e));
                self->session().set_torque(!self->session().any_torque());
                self->refresh();
            },
            this, &torque_label_);
        bus_ = make_note(scr, "", 426);
    }

    void refresh_page() override {
        const RozServos& sv = session().servos();
        char buf[64];
        for (int i = 0; i < RozServos::kCount; ++i) {
            lv_obj_t* l = temps_[i];
            if (!l) continue;
            if (sv.has) {
                std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", sv.temp[i]);
                set_text(l, buf);
                set_text_color(l, temp_color(sv.temp[i]));
            } else {
                set_text(l, "--");
                set_text_color(l, kDim);
            }
        }
        const auto temp_text = [&](int id) {
            if (!sv.has) return std::string("#ECEFF1 --#");
            char t[24];
            const lv_color32_t c = lv_color_to_32(temp_color(sv.temp[id - 1]), LV_OPA_COVER);
            std::snprintf(t, sizeof(t), "#%02X%02X%02X %d\xC2\xB0#", c.red, c.green, c.blue, sv.temp[id - 1]);
            return std::string(t);
        };
        std::snprintf(buf, sizeof(buf), "head %s %s", temp_text(13).c_str(), temp_text(16).c_str());
        set_text(head_label_, buf);
        std::snprintf(buf, sizeof(buf), "tail %s %s", temp_text(14).c_str(), temp_text(15).c_str());
        set_text(tail_label_, buf);

        set_text(torque_label_, session().any_torque() || !sv.has ? "RELAX ALL" : "TORQUE ON");
        if (sv.has) {
            const auto [lo, hi] = std::minmax_element(sv.volts.begin(), sv.volts.end());
            std::snprintf(buf, sizeof(buf), "bus %.1f-%.1f V", *lo, *hi);
            set_text(bus_, buf);
        } else {
            set_text(bus_, "");
        }

        // Pose, and ease the drawing's centre toward the new pose's bounding box.
        pose_ = pose_from(s());
        const Vec mid = bbox_centre(pose_);
        const float tx = kC - mid.y * kS, ty = (kAreaTop + kAreaBottom) / 2 + mid.x * kS;
        if (!placed_) {
            cx_ = tx, cy_ = ty, placed_ = true;
        } else {
            cx_ += (tx - cx_) * 0.25f;
            cy_ += (ty - cy_) * 0.25f;
        }
        const lv_point_t c0 = screen({0, 0});
        lv_obj_set_pos(core_, c0.x - int32_t(std::lround(roz_pose_geom::kCoreCentreX)),
                       c0.y - int32_t(std::lround(roz_pose_geom::kCoreCentreY)));
        const lv_point_t pv = screen(kNeck);
        lv_obj_set_pos(head_, pv.x - int32_t(std::lround(roz_pose_geom::kHeadPivotX)),
                       pv.y - int32_t(std::lround(roz_pose_geom::kHeadPivotY)));
        lv_image_set_rotation(head_, int32_t(std::lround(pose_.head_yaw * 10)));
        const lv_point_t tj = screen(pose_.tail_joint);
        lv_obj_update_layout(tail_label_);
        const int32_t tw = lv_obj_get_width(tail_label_);
        int32_t tx_label = tj.x + 16;
        if (tx_label + tw > 330) tx_label = tj.x - 16 - tw;   // the RR card is to the right
        lv_obj_set_pos(tail_label_, std::max<int32_t>(tx_label, 146), tj.y + 4);

        // Redraw Roz when the pose (as drawn, to the pixel) or a servo's
        // colour or torque changes.
        std::vector<int32_t> sig = {c0.x, c0.y, sv.has};
        for (int i = 0; i < 4; ++i) {
            for (const Vec v : {pose_.hip[i], pose_.foot[i]}) {
                const lv_point_t q = screen(v);
                sig.push_back(q.x), sig.push_back(q.y);
            }
        }
        for (const Vec v : {pose_.tail_joint, pose_.tail_tip}) {
            const lv_point_t q = screen(v);
            sig.push_back(q.x), sig.push_back(q.y);
        }
        sig.push_back(int32_t(std::lround(pose_.head_yaw * 10)));
        for (int i = 0; i < RozServos::kCount; ++i) {
            sig.push_back(sv.has ? int32_t(lv_color_to_u32(temp_color(sv.temp[i]))) : 0);
            sig.push_back(sv.has && sv.torque[i]);
        }
        if (changed(drawn_, std::move(sig))) {
            lv_obj_invalidate(legs_);
            lv_obj_invalidate(dots_);
        }
    }

private:
    static constexpr int kLegIds[4][3] = {{1, 3, 5}, {2, 4, 6}, {7, 9, 11}, {8, 10, 12}};

    lv_point_t screen(Vec v) const {
        return {int32_t(std::lround(cx_ + v.y * kS)), int32_t(std::lround(cy_ - v.x * kS))};
    }

    // A servo-sized bar from a to b: `w` mm wide, with an edge line if given.
    void bar(const Painter& p, Vec a, Vec b, float w, lv_color_t fill, const lv_color_t* edge = nullptr) const {
        const int32_t px = std::max<int32_t>(1, int32_t(std::lround(w * kS)));
        if (edge) p.line(screen(a), screen(b), *edge, px + 2);
        p.line(screen(a), screen(b), fill, px);
    }

    static void draw_legs_cb(lv_event_t* e) {
        static_cast<ServosPage*>(lv_event_get_user_data(e))->draw_legs(on_screen(painter_for(e)));
    }
    static void draw_dots_cb(lv_event_t* e) {
        static_cast<ServosPage*>(lv_event_get_user_data(e))->draw_dots(on_screen(painter_for(e)));
    }

    void draw_legs(const Painter& p) const {
        for (int i = 0; i < 4; ++i) {
            const Vec h = pose_.hip[i], f = pose_.foot[i];
            bar(p, h, lerp(h, f, 0.45f), 30, kServo, &kEdge);
            bar(p, lerp(h, f, 0.38f), lerp(h, f, 0.52f), 30, kBracket);
            bar(p, lerp(h, f, 0.55f), f, 30, kServo, &kEdge);
            bar(p, lerp(h, f, 0.93f), lerp(h, f, 1.03f), 28, kBracket);
        }
        const Vec j = pose_.tail_joint, t = pose_.tail_tip;
        bar(p, {-96, 0}, kTailBase, 32, kServo, &kEdge);
        bar(p, kTailBase, j, 32, kServo, &kEdge);
        bar(p, j, lerp(j, t, 0.35f), 26, kPlate, &kEdge);
        bar(p, lerp(j, t, 0.35f), t, 11, kPlate, &kEdge);
        p.disc(screen(t), int32_t(std::lround(13 * kS + 0.8f)), kShell, LV_OPA_COVER, 1, kShellEdge);
    }

    void draw_dots(const Painter& p) const {
        const RozServos& sv = session_const().servos();
        const auto dot = [&](int id, Vec at) {
            const lv_color_t col = sv.has ? temp_color(sv.temp[id - 1]) : kDim;
            const bool on = sv.has && sv.torque[id - 1];
            p.disc(screen(at), 7, on ? col : kConeBg, LV_OPA_COVER, 3, col);
        };
        for (int i = 0; i < 4; ++i) {
            const Vec h = pose_.hip[i], f = pose_.foot[i];
            dot(kLegIds[i][0], h);
            dot(kLegIds[i][1], lerp(h, f, 0.45f));
            dot(kLegIds[i][2], lerp(h, f, 0.8f));
        }
        dot(13, turn({150, 0}, kNeck, pose_.head_yaw));
        dot(16, turn({235, 0}, kNeck, pose_.head_yaw));
        dot(14, kTailBase);
        dot(15, pose_.tail_joint);
    }

    const SensorSession& session_const() const { return const_cast<ServosPage*>(this)->session(); }

    lv_obj_t* legs_ = nullptr;
    lv_obj_t* core_ = nullptr;
    lv_obj_t* head_ = nullptr;
    lv_obj_t* dots_ = nullptr;
    lv_obj_t* temps_[RozServos::kCount] = {};
    lv_obj_t* head_label_ = nullptr;
    lv_obj_t* tail_label_ = nullptr;
    lv_obj_t* torque_btn_ = nullptr;
    lv_obj_t* torque_label_ = nullptr;
    lv_obj_t* bus_ = nullptr;
    Pose pose_;
    std::vector<int32_t> drawn_;
    bool placed_ = false;
    float cx_ = kC, cy_ = kC;  // screen position of the body centre
};

}  // namespace

ChainPtr make_roz_sensors(board::Board& b, comms::Robot& robot) {
    auto session = std::make_shared<SensorSession>(b, robot);
    return std::make_shared<WindowChain>(
        "ROZ sensors", std::vector<WindowPtr>{std::make_shared<RangesPage>("Ranges", session),
                                              std::make_shared<HistoryPage>("Range history", session),
                                              std::make_shared<ImuPage>("IMU", session),
                                              std::make_shared<FlowPage>("Flow", session),
                                              std::make_shared<PowerPage>("Power", session),
                                              std::make_shared<ServosPage>("Servos", session)});
}

}  // namespace ui
