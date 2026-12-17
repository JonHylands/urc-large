#include "ui/screens/roz_run.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>

#include "esp_log.h"
#include "esp_timer.h"
#include "ui/backdrop.h"
#include "ui/images/roz_topdown.h"
#include "ui/screens/roz_draw.h"
#include "ui/theme.h"

namespace ui {

using namespace roz_draw;

namespace {

constexpr const char* TAG = "roz";

constexpr uint32_t kRefreshMs = 200;
constexpr int64_t kLinkTimeoutMs = 1500;
constexpr uint32_t kEndHoldMs = 1000;

// Radar geometry (from the design): the head's front edge sits here, and a
// cone at full range (1.3 m, the sensors' short mode) is kConeMax px long.
constexpr int32_t kHeadX = kC;
constexpr int32_t kHeadY = 280;  // low enough that the status pill hides the tail
constexpr int32_t kRingR = 226;           // heading ring, centre of its band
constexpr int32_t kRingWidth = 24;

bool contains_nocase(const std::string& s, const char* what) {
    std::string a = s, b = what;
    for (auto& c : a) c = char(std::tolower(static_cast<unsigned char>(c)));
    for (auto& c : b) c = char(std::tolower(static_cast<unsigned char>(c)));
    return a.find(b) != std::string::npos;
}

// Roz sends a target even when it has none (Wander): an empty name means none.
bool has_target(const comms::Telemetry& t) { return t.has_target && !t.target_name.empty(); }

// Bearing in Roz's frame (0 = +x, increasing toward +y), degrees.
float bearing_deg(float x, float y, float tx, float ty) {
    return wrap360(std::atan2(ty - y, tx - x) / kDegToRad);
}

}  // namespace

// ---------------------------------------------------------------------------
// RunSession
// ---------------------------------------------------------------------------

RunSession::RunSession(board::Board& b, comms::Robot& robot, std::string mission)
    : board_(b), robot_(robot), mission_(std::move(mission)) {
    robot_.clear_telemetry();
    trail_.push_back({0, 0});  // missions start at Roz's origin
    listener_ = comms::Link::get().subscribe([this](comms::Robot& r, const cJSON*) {
        if (&r == &robot_) on_packet(r.telemetry());
    });
    cJSON* extra = cJSON_CreateObject();
    cJSON_AddStringToObject(extra, "mission_name", mission_.c_str());
    robot_.send_type("MISSION-STARTED", extra);
    Navigator::get().set_screensaver_enabled(false);
    ESP_LOGI(TAG, "mission '%s' started (paused)", mission_.c_str());
}

RunSession::~RunSession() {
    comms::Link::get().unsubscribe(listener_);
    robot_.send_type("MISSION-ENDED");
    Navigator::get().set_screensaver_enabled(true);
    ESP_LOGI(TAG, "mission '%s' ended after %d s, walked %.1f m", mission_.c_str(), int(elapsed_ms() / 1000),
             walked_mm_ / 1000.0f);
}

void RunSession::toggle_pause() {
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
}

int64_t RunSession::elapsed_ms() const {
    int64_t ms = run_ms_;
    if (running_since_us_) ms += (esp_timer_get_time() - running_since_us_) / 1000;
    return ms;
}

float RunSession::urc_volts() {
    const int64_t now = esp_timer_get_time();
    if (!urc_volts_at_us_ || now - urc_volts_at_us_ > 1'000'000) {
        urc_volts_ = board_.battery.volts();
        urc_volts_at_us_ = now;
    }
    return urc_volts_;
}

void RunSession::on_packet(const comms::Telemetry& t) {
    if (t.has_pos) {
        const Point p{t.x, t.y};
        const Point& last = trail_.back();
        const float d = std::hypot(p.x - last.x, p.y - last.y);
        if (d >= 30) {  // mm: skip jitter
            walked_mm_ += d;
            trail_.push_back(p);
            if (trail_.size() > 600) {  // keep it bounded: drop every other point
                std::vector<Point> thin;
                thin.reserve(301);
                for (size_t i = 0; i < trail_.size(); i += 2) thin.push_back(trail_[i]);
                thin.push_back(trail_.back());
                trail_ = std::move(thin);
            }
        }
    }
    // A new target name means the previous one was reached.
    if (t.has_target) {
        if (has_last_target_ && t.target_name != last_target_ && !last_target_.empty()) {
            reached_.push_back({last_target_at_, last_target_});
        }
        last_target_ = t.target_name;
        last_target_at_ = {t.tx, t.ty};
        has_last_target_ = true;
    }
    const bool avoiding = contains_nocase(t.nav, "obstacle") || contains_nocase(t.nav, "avoid");
    if (avoiding && !avoiding_) ++avoided_;
    avoiding_ = avoiding;
}

// ---------------------------------------------------------------------------
// RunPage: what every page shares (tap to pause, overlay, refresh timer)
// ---------------------------------------------------------------------------

namespace {

class RunPage : public Window {
public:
    RunPage(std::string name, std::shared_ptr<RunSession> session)
        : Window(std::move(name)), session_(std::move(session)) {}
    ~RunPage() override { stop(); }

    void on_activate() override {
        refresh();
        if (!timer_) {
            timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<RunPage*>(lv_timer_get_user_data(t))->refresh(); },
                                     kRefreshMs, this);
        }
    }
    void on_deactivate() override { stop(); }
    uint32_t pop_hold_ms() const override { return kEndHoldMs; }
    bool owns_edge_presses() const override { return true; }  // a swipe must never toggle pause
    const char* pop_hold_hint() const override { return "hold to end mission"; }

protected:
    virtual void build_page(lv_obj_t* scr) = 0;
    virtual void refresh_page() = 0;

    void build(lv_obj_t* scr) override {
        backdrop::apply(scr, kRoz);
        lv_obj_set_clickable(scr, true);
        lv_obj_add_event_cb(
            scr,
            [](lv_event_t* e) {
                auto* self = static_cast<RunPage*>(lv_event_get_user_data(e));
                self->session_->toggle_pause();
                self->refresh();
            },
            LV_EVENT_CLICKED, this);
        build_page(scr);
        build_overlay(scr);
    }

    RunSession& session() { return *session_; }
    comms::Robot& robot() { return session_->robot(); }
    const comms::Telemetry& t() { return session_->robot().telemetry(); }

    // "link ok" etc. as three signal bars' worth: 0 = none (stale), 1..3.
    int link_bars() {
        const int64_t since = robot().ms_since_heard();
        if (since < 0 || since > kLinkTimeoutMs) return 0;
        const int rssi = robot().rssi();
        return rssi > -60 ? 3 : (rssi > -75 ? 2 : 1);
    }

private:
    void stop() {
        if (timer_) {
            lv_timer_delete(timer_);
            timer_ = nullptr;
        }
    }

    void refresh() {
        if (!built()) return;
        refresh_page();
        lv_obj_set_hidden(overlay_, !session_->paused());
        if (session_->paused()) {
            const int64_t s = session_->elapsed_ms() / 1000;
            if (s == 0) {
                lv_label_set_text_fmt(overlay_info_, "%s", session_->mission().c_str());
            } else {
                lv_label_set_text_fmt(overlay_info_, "%s  %02d:%02d so far", session_->mission().c_str(),
                                      int(s / 60), int(s % 60));
            }
            lv_label_set_text(overlay_hint_, s == 0 ? "tap anywhere to start" : "tap anywhere to walk");
        }
    }

    void build_overlay(lv_obj_t* scr) {
        const Palette& pal = palette();
        overlay_ = lv_obj_create(scr);
        lv_obj_remove_style_all(overlay_);
        lv_obj_set_size(overlay_, 480, 480);
        lv_obj_set_style_bg_color(overlay_, pal.background, 0);
        lv_obj_set_style_bg_opa(overlay_, LV_OPA_70, 0);
        lv_obj_set_clickable(overlay_, false);

        lv_obj_t* paused = make_label(overlay_, &lv_font_montserrat_48, pal.alert);
        lv_label_set_text(paused, "PAUSED");
        lv_obj_align(paused, LV_ALIGN_TOP_MID, 0, 92);

        lv_obj_t* ring = lv_obj_create(overlay_);
        lv_obj_remove_style_all(ring);
        lv_obj_set_size(ring, 132, 132);
        lv_obj_align(ring, LV_ALIGN_TOP_MID, 0, 160);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(ring, 4, 0);
        lv_obj_set_style_border_color(ring, pal.good, 0);
        lv_obj_set_style_bg_color(ring, mix(kConeBg, pal.good, 0.08f), 0);
        lv_obj_set_style_bg_opa(ring, LV_OPA_COVER, 0);
        lv_obj_set_clickable(ring, false);
        lv_obj_t* play = make_label(ring, &lv_font_montserrat_48, pal.good);
        lv_label_set_text(play, LV_SYMBOL_PLAY);
        lv_obj_align(play, LV_ALIGN_CENTER, 4, 0);

        overlay_hint_ = make_label(overlay_, &lv_font_montserrat_20, kText);
        lv_obj_align(overlay_hint_, LV_ALIGN_TOP_MID, 0, 308);
        overlay_info_ = make_label(overlay_, &lv_font_montserrat_20, kDim);
        lv_obj_align(overlay_info_, LV_ALIGN_TOP_MID, 0, 340);

        lv_obj_t* end = make_label(overlay_, &lv_font_montserrat_14, pal.warning);
        lv_label_set_text(end, LV_SYMBOL_UP "\nswipe up and hold to end");
        lv_obj_align(end, LV_ALIGN_TOP_MID, 0, 388);
    }

    std::shared_ptr<RunSession> session_;
    lv_timer_t* timer_ = nullptr;
    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* overlay_hint_ = nullptr;
    lv_obj_t* overlay_info_ = nullptr;
};

// ---------------------------------------------------------------------------
// Radar page
// ---------------------------------------------------------------------------

class RadarPage : public RunPage {
public:
    using RunPage::RunPage;

protected:
    // Redraw only what changed: the heading ring when the heading or the
    // target's bearing moves by a degree, the cones (their own small box)
    // when a range moves by a pixel, and labels and styles when their value
    // changes. Invalidating the whole screen every refresh cost ~90 ms a frame.
    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        // The ring's band and the cones' backgrounds never change: bake them
        // into the backdrop, so redrawing the ticks or a range doesn't
        // redraw them too.
        backdrop::bake(scr, kRoz, [](const Painter& p) {
            p.ring({kC, kC}, kRingR + kRingWidth / 2, kRingWidth, kRing);
            for (int i = 0; i < 5; ++i) {
                p.wedge(sensor_at(i), float(roz_topdown_geom::kSensors[i].angle), kConeHalf, kConeMax, kConeBg);
            }
        });
        ring_ = make_canvas(scr, &RadarPage::draw_ring_cb, this);
        cones_ = make_canvas(scr, &RadarPage::draw_cones_cb, this);
        lv_obj_set_size(cones_, kConesW, kConesH);
        lv_obj_set_pos(cones_, kConesX, kConesY);

        lv_obj_t* img = lv_image_create(scr);
        lv_image_set_src(img, &roz_topdown);
        lv_obj_set_pos(img, kHeadX - roz_topdown_geom::kAnchorX, kHeadY - roz_topdown_geom::kAnchorY);
        lv_obj_set_clickable(img, false);

        heading_ = make_label(scr, &lv_font_montserrat_28, kText);
        lv_obj_align(heading_, LV_ALIGN_TOP_MID, 0, 42);
        nav_ = make_label(scr, &lv_font_montserrat_20, pal.label);
        lv_obj_align(nav_, LV_ALIGN_TOP_MID, 0, 76);

        target_ = make_label(scr, &lv_font_montserrat_14, pal.title);
        lv_label_set_recolor(target_, true);
        for (auto& l : range_labels_) {
            l = make_label(scr, &lv_font_montserrat_14, pal.good);
            lv_obj_set_style_bg_color(l, pal.background, 0);
            lv_obj_set_style_bg_opa(l, LV_OPA_50, 0);
            lv_obj_set_style_radius(l, 4, 0);
            lv_obj_set_style_pad_hor(l, 3, 0);
        }

        pill_ = lv_obj_create(scr);
        lv_obj_remove_style_all(pill_);
        lv_obj_set_size(pill_, 210, 38);
        lv_obj_align(pill_, LV_ALIGN_TOP_MID, 0, 386);
        lv_obj_set_style_radius(pill_, 19, 0);
        lv_obj_set_style_border_width(pill_, 2, 0);
        lv_obj_set_style_bg_opa(pill_, LV_OPA_COVER, 0);
        lv_obj_set_clickable(pill_, false);
        status_ = make_label(pill_, &lv_font_montserrat_20, pal.good);
        lv_obj_center(status_);

        power_ = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_label_set_recolor(power_, true);
        lv_obj_align(power_, LV_ALIGN_TOP_MID, -12, 432);
        for (int i = 0; i < 3; ++i) {
            bars_[i] = lv_obj_create(scr);
            lv_obj_remove_style_all(bars_[i]);
            lv_obj_set_size(bars_[i], 4, 5 + 4 * i);
            lv_obj_set_style_bg_opa(bars_[i], LV_OPA_COVER, 0);
            lv_obj_set_clickable(bars_[i], false);
        }
        drawn_heading_ = kNone;  // a fresh screen draws everything
        for (int& px : drawn_cones_) px = kNone - 1;
    }

    void refresh_page() override {
        const Palette& pal = palette();
        const comms::Telemetry& tm = t();
        char buf[64];

        if (tm.has_heading) {
            std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", int(std::lround(wrap360(tm.heading))) % 360);
            set_text(heading_, buf);
        } else {
            set_text(heading_, "---");
        }
        set_text(nav_, tm.nav.c_str());

        // Target: name and distance beside its marker on the ring.
        const bool target = has_target(tm) && tm.has_pos && tm.has_heading;
        lv_obj_set_hidden(target_, !target);
        int marker = kNone;
        if (target) {
            const float rel = bearing_deg(tm.x, tm.y, tm.tx, tm.ty) - tm.heading;
            const float dist = std::hypot(tm.tx - tm.x, tm.ty - tm.y);
            const std::string name = tm.target_name.empty() ? "TARGET" : tm.target_name;
            std::snprintf(buf, sizeof(buf), "%s\n#ECEFF1 %s#", name.c_str(), metres_text(dist).c_str());
            set_text(target_, buf);
            // The marker sits at the true bearing; the label keeps out of the
            // heading readout (top) and the status pill (bottom).
            float at = wrap360(rel);
            if (at > 180) at -= 360;  // -180..180, + = right
            const float side = at < 0 ? -1.0f : 1.0f;
            const float mag = std::fabs(at);
            const float label_at = side * (mag < 40 ? 40 : mag > 130 ? 130 : mag);
            place(target_, polar({kC, kC}, label_at, 178));
            marker = int(std::lround(wrap360(rel))) % 360;
        }

        // The ring turns with the heading; redraw it when that or the marker moves.
        const int heading = tm.has_heading ? int(std::lround(wrap360(tm.heading))) % 360 : 0;
        if (heading != drawn_heading_ || marker != drawn_marker_) {
            drawn_heading_ = heading;
            drawn_marker_ = marker;
            invalidate_ring(ring_, {kC, kC}, kRingInner, 240);
        }

        // Range numbers at the end of each cone; the cones when one moves a pixel.
        bool cones_changed = false;
        for (int i = 0; i < 5; ++i) {
            lv_obj_t* l = range_labels_[i];
            lv_obj_set_hidden(l, !tm.has_ranges);
            const int px = tm.has_ranges ? int(std::lround(cone_px(tm.ranges[i]))) : kNone;
            if (px != drawn_cones_[i]) {
                drawn_cones_[i] = px;
                cones_changed = true;
            }
            if (!tm.has_ranges) continue;
            const auto& s = roz_topdown_geom::kSensors[i];
            const float mm = tm.ranges[i];
            set_text(l, mm_text(mm).c_str());
            set_text_color(l, range_color(mm));
            float r = std::min(mm, kRangeMaxMm) / kRangeMaxMm * kConeMax + 16;
            if (s.angle == -90 || s.angle == 90) r = std::max(r, 64.0f);  // clear of the legs
            place(l, polar(sensor_at(i), float(s.angle), r));
        }
        if (cones_changed) lv_obj_invalidate(cones_);

        // Status pill and power row (hidden behind the pause overlay).
        const bool paused = session().paused();
        lv_obj_set_hidden(pill_, paused);
        lv_obj_set_hidden(power_, paused);
        for (auto* b : bars_) lv_obj_set_hidden(b, paused);
        const lv_color_t col = paused ? pal.alert : pal.good;
        const int64_t s = session().elapsed_ms() / 1000;
        std::snprintf(buf, sizeof(buf), "%s   %02d:%02d", paused ? "PAUSED" : "RUNNING", int(s / 60), int(s % 60));
        set_text(status_, buf);
        set_text_color(status_, col);
        set_border_color(pill_, col);
        set_bg_color(pill_, lv_color_mix(col, palette().background, 28));

        // Power and link.
        char rv[24] = "--";
        if (tm.has_volts) std::snprintf(rv, sizeof(rv), "%.1fV", tm.volts);
        std::snprintf(buf, sizeof(buf), "ROZ #4CAF50 %s#   URC #4CAF50 %.2fV#", rv, session().urc_volts());
        set_text(power_, buf);
        lv_obj_update_layout(power_);
        const int bars = link_bars();
        const int32_t bx = lv_obj_get_x(power_) + lv_obj_get_width(power_) + 10;
        for (int i = 0; i < 3; ++i) {
            lv_obj_set_pos(bars_[i], bx + i * 7, 432 + 14 - (5 + 4 * i));
            set_bg_color(bars_[i], i < bars ? pal.good : (paused ? kTickMinor : pal.alert));
        }
    }

private:
    static constexpr int kNone = -1000;
    // The cones' box: every cone at full range, outlines and the obstacle arcs.
    static constexpr int32_t kConesX = 98, kConesY = 138, kConesW = 284, kConesH = 186;
    // The ring's inner edge, inside the degree marks (r 203, so down to ~191)
    // and the target marker.
    static constexpr int32_t kRingInner = 188;

    static float cone_px(float mm) { return std::max(std::min(mm, kRangeMaxMm) / kRangeMaxMm * kConeMax, 3.0f); }

    static lv_point_t sensor_at(int i) {
        const auto& s = roz_topdown_geom::kSensors[i];
        return {kHeadX + int32_t(std::lround(s.dx)), kHeadY + int32_t(std::lround(s.dy))};
    }

    static void draw_ring_cb(lv_event_t* e) {
        static_cast<RadarPage*>(lv_event_get_user_data(e))->draw_ring(painter_for(e));
    }
    static void draw_cones_cb(lv_event_t* e) {
        // Draw in screen coordinates: shift the origin back by the box's position.
        Painter p = painter_for(e);
        p.o.x -= kConesX;
        p.o.y -= kConesY;
        static_cast<RadarPage*>(lv_event_get_user_data(e))->draw_cones(p);
    }

    void draw_ring(const Painter& p) {
        const Palette& pal = palette();
        const comms::Telemetry& tm = t();
        const lv_point_t c = {kC, kC};

        // Heading ring: it turns so Roz's heading is at the top. Roz's yaw is
        // relative to where it started, so the ring is marked in degrees, not N/E/S/W.
        const float h = tm.has_heading ? tm.heading : 0;
        for (int deg = 0; deg < 360; deg += 10) {
            const bool major = deg % 30 == 0;
            const float a = float(deg) - h;
            p.line(polar(c, a, 236), polar(c, a, major ? 224 : 230), major ? kTickMajor : kTickMinor, major ? 2 : 1);
        }
        static const char* kMarks[] = {"0", "90", "180", "270"};
        for (int i = 0; i < 4; ++i) {
            // Not where they'd sit on the heading readout or the power row.
            const float a = wrap360(float(i * 90) - h);
            if (a < 22 || a > 338 || (a > 136 && a < 224)) continue;
            p.text(polar(c, a, 203), kMarks[i], &lv_font_montserrat_14, i == 0 ? pal.alert : kTickMajor);
        }
        // Index: Roz's heading, just inside the ring (the page dots sit on the ring).
        p.triangle({kC, 28}, {kC - 8, 40}, {kC + 8, 40}, pal.title);

        if (has_target(tm) && tm.has_pos && tm.has_heading) {
            const float rel = bearing_deg(tm.x, tm.y, tm.tx, tm.ty) - h;
            const lv_point_t m = polar(c, rel, kRingR);
            const lv_point_t tip = polar(m, rel, 11), back = polar(m, rel, -11);
            const lv_point_t l = polar(m, rel - 90, 9), r = polar(m, rel + 90, 9);
            p.triangle(tip, l, r, pal.title);
            p.triangle(back, l, r, pal.title);
        }
    }

    void draw_cones(const Painter& p) {
        const Palette& pal = palette();
        const comms::Telemetry& tm = t();
        // Range cones from the sensors on Roz's head (their backgrounds are baked).
        for (int i = 0; i < 5; ++i) {
            const lv_point_t o = sensor_at(i);
            const float a = float(roz_topdown_geom::kSensors[i].angle);
            if (tm.has_ranges) {
                const float r = cone_px(tm.ranges[i]);
                const lv_color_t col = range_color(tm.ranges[i]);
                p.wedge(o, a, kConeHalf, r, mix(kConeBg, col, 0.5f));  // 50% over the cone
                p.wedge_outline(o, a, kConeHalf, r, col, 2);
            } else {
                p.wedge_outline(o, a, kConeHalf, kConeMax, kConeBgEdge, 1);
            }
            p.dashed_arc(o, int32_t(kObstacleMm / kRangeMaxMm * kConeMax), a - kConeHalf, a + kConeHalf, 3, pal.alert,
                         LV_OPA_60);
        }
    }

    lv_obj_t* ring_ = nullptr;
    lv_obj_t* cones_ = nullptr;
    lv_obj_t* heading_ = nullptr;
    lv_obj_t* nav_ = nullptr;
    lv_obj_t* target_ = nullptr;
    lv_obj_t* range_labels_[5] = {};
    lv_obj_t* pill_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* power_ = nullptr;
    lv_obj_t* bars_[3] = {};
    int drawn_heading_ = kNone;
    int drawn_marker_ = kNone;
    int drawn_cones_[5] = {kNone - 1, kNone - 1, kNone - 1, kNone - 1, kNone - 1};
};

// ---------------------------------------------------------------------------
// Map page
// ---------------------------------------------------------------------------

class MapPage : public RunPage {
public:
    using RunPage::RunPage;

protected:
    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        canvas_ = make_canvas(scr, &MapPage::draw_cb, this);
        title_ = make_label(scr, &lv_font_montserrat_20, pal.title);
        lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, 40);
        scale_ = make_label(scr, &lv_font_montserrat_14, kText);
        target_ = make_label(scr, &lv_font_montserrat_14, pal.title);
        start_ = make_label(scr, &lv_font_montserrat_14, kText);
        lv_label_set_text(start_, "START");

        lv_obj_t* row = lv_obj_create(scr);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 300, LV_SIZE_CONTENT);
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 372);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_clickable(row, false);
        static const char* kNames[] = {"walked", "to target", "avoided"};
        for (int i = 0; i < 3; ++i) {
            lv_obj_t* cell = lv_obj_create(row);
            lv_obj_remove_style_all(cell);
            lv_obj_set_size(cell, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_clickable(cell, false);
            lv_obj_t* n = make_label(cell, &lv_font_montserrat_14, kDim);
            lv_label_set_text(n, kNames[i]);
            stats_[i] = make_label(cell, &lv_font_montserrat_20, i == 1 ? pal.title : (i == 2 ? pal.warning : kText));
        }
    }

    void refresh_page() override {
        const comms::Telemetry& tm = t();
        std::string title = session().mission();
        for (auto& ch : title) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        lv_label_set_text(title_, title.c_str());

        fit();
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%g m", grid_m_);
        lv_label_set_text(scale_, buf);
        // Beside the bar (centred on the screen), not on it.
        lv_obj_set_pos(scale_, kC + int32_t(grid_m_ * ppm_ / 2) + 8, 87);

        lv_label_set_text(stats_[0], metres_text(session().walked_mm()).c_str());
        if (has_target(tm) && tm.has_pos) {
            lv_label_set_text(stats_[1], metres_text(std::hypot(tm.tx - tm.x, tm.ty - tm.y)).c_str());
        } else {
            lv_label_set_text(stats_[1], "--");
        }
        lv_label_set_text_fmt(stats_[2], "%dx", session().avoided());

        lv_obj_set_hidden(target_, !has_target(tm));
        if (has_target(tm)) {
            lv_label_set_text(target_, tm.target_name.empty() ? "TARGET" : tm.target_name.c_str());
            const lv_point_t s = to_screen(tm.tx, tm.ty);
            place(target_, {s.x, s.y + 28});
        }
        const lv_point_t o = to_screen(0, 0);
        place(start_, {o.x, o.y + 22});
        // A target at the start (heading home) is labelled already.
        const bool target_at_start = has_target(tm) && std::hypot(tm.tx, tm.ty) < 300;
        lv_obj_set_hidden(start_, target_at_start);
        lv_obj_invalidate(canvas_);
    }

private:
    // Choose a scale and centre so the trail, start, target and Roz all fit.
    void fit() {
        const comms::Telemetry& tm = t();
        float x0 = 0, x1 = 0, y0 = 0, y1 = 0;
        auto add = [&](float x, float y) {
            x0 = std::min(x0, x);
            x1 = std::max(x1, x);
            y0 = std::min(y0, y);
            y1 = std::max(y1, y);
        };
        for (const auto& p : session().trail()) add(p.x, p.y);
        for (const auto& c : session().reached()) add(c.at.x, c.at.y);
        if (has_target(tm)) add(tm.tx, tm.ty);
        if (tm.has_pos) add(tm.x, tm.y);
        cx_ = (x0 + x1) / 2;
        cy_ = (y0 + y1) / 2;
        static const float kPxPerM[] = {120, 80, 60, 40, 30, 20, 15, 10, 6, 4, 2, 1};
        const float w = std::max(x1 - x0, 1.0f) / 1000, h = std::max(y1 - y0, 1.0f) / 1000;
        ppm_ = kPxPerM[sizeof(kPxPerM) / sizeof(kPxPerM[0]) - 1];
        for (float k : kPxPerM) {
            if (w * k <= 280 && h * k <= 230) {
                ppm_ = k;
                break;
            }
        }
        grid_m_ = ppm_ >= 15 ? 1 : (ppm_ >= 4 ? 5 : 10);
    }

    lv_point_t to_screen(float x_mm, float y_mm) const {
        return {kC + int32_t(std::lround((x_mm - cx_) / 1000 * ppm_)),
                kMapCy + int32_t(std::lround((y_mm - cy_) / 1000 * ppm_))};
    }

    static void draw_cb(lv_event_t* e) { static_cast<MapPage*>(lv_event_get_user_data(e))->draw(painter_for(e)); }

    void draw(const Painter& p) {
        const Palette& pal = palette();
        const comms::Telemetry& tm = t();

        // Grid, aligned to whole grid steps in Roz's frame.
        const float step = grid_m_ * ppm_;
        const lv_point_t o = to_screen(0, 0);
        for (float x = std::fmod(float(o.x), step); x < 480; x += step) {
            p.line({int32_t(x), 0}, {int32_t(x), 479}, kGrid, 1);
        }
        for (float y = std::fmod(float(o.y), step); y < 480; y += step) {
            p.line({0, int32_t(y)}, {479, int32_t(y)}, kGrid, 1);
        }
        // Scale bar.
        const int32_t s0 = kC - int32_t(step / 2), s1 = s0 + int32_t(step);
        p.line({s0, 96}, {s1, 96}, kText, 3);
        p.line({s0, 90}, {s0, 102}, kText, 2);
        p.line({s1, 90}, {s1, 102}, kText, 2);

        // Trail.
        const auto& trail = session().trail();
        for (size_t i = 1; i < trail.size(); ++i) {
            p.line(to_screen(trail[i - 1].x, trail[i - 1].y), to_screen(trail[i].x, trail[i].y), pal.label, 4,
                   LV_OPA_80);
        }
        if (tm.has_pos && !trail.empty()) p.line(to_screen(trail.back().x, trail.back().y), to_screen(tm.x, tm.y),
                                                 pal.label, 4, LV_OPA_80);

        p.square(o, 9, kText, 3);  // start
        for (const auto& c : session().reached()) {
            p.disc(to_screen(c.at.x, c.at.y), 8, lv_color_black(), LV_OPA_TRANSP, 2, pal.title);
        }

        if (has_target(tm)) {
            const lv_point_t s = to_screen(tm.tx, tm.ty);
            p.disc(s, 16, lv_color_black(), LV_OPA_TRANSP, 2, pal.title);
            p.disc(s, 6, pal.title);
            if (tm.has_pos) {
                const lv_point_t r = to_screen(tm.x, tm.y);
                lv_draw_line_dsc_t d;
                lv_draw_line_dsc_init(&d);
                const lv_point_t a = p.at(r), b = p.at(s);
                d.p1 = {a.x, a.y};
                d.p2 = {b.x, b.y};
                d.color = pal.title;
                d.width = 2;
                d.dash_width = 4;
                d.dash_gap = 6;
                lv_draw_line(p.layer, &d);
            }
        }

        // Roz: an arrow along its heading (same frame as the positions).
        if (tm.has_pos) {
            const lv_point_t r = to_screen(tm.x, tm.y);
            const float h = (tm.has_heading ? tm.heading : 0) + 90;  // Roz 0 = +x = screen right
            const lv_point_t tip = polar(r, h, 16), back = polar(r, h, -6);
            const lv_point_t l = polar(r, h - 145, 14), rr = polar(r, h + 145, 14);
            p.triangle(tip, l, back, kRoz);
            p.triangle(tip, back, rr, kRoz);
        }
    }

    static constexpr int32_t kMapCy = 222;
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* scale_ = nullptr;
    lv_obj_t* target_ = nullptr;
    lv_obj_t* start_ = nullptr;
    lv_obj_t* stats_[3] = {};
    float cx_ = 0, cy_ = 0, ppm_ = 40, grid_m_ = 1;
};

// ---------------------------------------------------------------------------
// Body page
// ---------------------------------------------------------------------------

class BodyPage : public RunPage {
public:
    using RunPage::RunPage;

protected:
    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        canvas_ = make_canvas(scr, &BodyPage::draw_cb, this);
        lv_obj_t* title = make_label(scr, &lv_font_montserrat_20, pal.title);
        lv_label_set_text(title, "BODY");
        lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 40);

        pitch_ = make_value(scr, "PITCH", 100, 196);
        roll_ = make_value(scr, "ROLL", 380, 196);

        lv_obj_t* grid = lv_obj_create(scr);
        lv_obj_remove_style_all(grid);
        lv_obj_set_size(grid, 300, LV_SIZE_CONTENT);
        lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 318);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(grid, 10, 0);
        lv_obj_set_clickable(grid, false);
        static const char* kNames[] = {"SERVO BUS", "HOTTEST SERVO", "POWER", "LOOP"};
        for (int i = 0; i < 4; ++i) {
            lv_obj_t* cell = lv_obj_create(grid);
            lv_obj_remove_style_all(cell);
            lv_obj_set_size(cell, 140, LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_clickable(cell, false);
            lv_obj_t* n = make_label(cell, &lv_font_montserrat_14, kDim);
            lv_label_set_text(n, kNames[i]);
            cells_[i] = make_label(cell, &lv_font_montserrat_20, kText);
        }
    }

    void refresh_page() override {
        const Palette& pal = palette();
        const comms::Telemetry& tm = t();
        if (tm.has_attitude) {
            lv_label_set_text_fmt(pitch_, "%d\xC2\xB0", int(std::lround(tm.pitch)));
            lv_label_set_text_fmt(roll_, "%d\xC2\xB0", int(std::lround(tm.roll)));
        } else {
            lv_label_set_text(pitch_, "--");
            lv_label_set_text(roll_, "--");
        }
        if (tm.has_volts) {
            lv_label_set_text_fmt(cells_[0], "%.1f V", tm.volts);
            lv_obj_set_style_text_color(cells_[0], tm.volts < 10.5f ? pal.alert : (tm.volts < 11.1f ? pal.warning : pal.good), 0);
        } else {
            lv_label_set_text(cells_[0], "--");
        }
        if (tm.has_hottest) {
            lv_label_set_text_fmt(cells_[1], "%d\xC2\xB0" "C  #%d", int(std::lround(tm.hottest_c)), tm.hottest_id);
            lv_obj_set_style_text_color(cells_[1], tm.hottest_c >= 65 ? pal.alert : (tm.hottest_c >= 50 ? pal.warning : pal.good), 0);
        } else {
            lv_label_set_text(cells_[1], "--");
        }
        lv_label_set_text(cells_[2], tm.power.empty() ? "--" : tm.power.c_str());
        if (tm.has_loop) {
            lv_label_set_text_fmt(cells_[3], "%.1f ms", tm.loop_ms);
            lv_obj_set_style_text_color(cells_[3], tm.loop_ms > 25 ? pal.warning : pal.good, 0);
        } else {
            lv_label_set_text(cells_[3], "--");
        }
        lv_obj_invalidate(canvas_);
    }

private:
    lv_obj_t* make_value(lv_obj_t* scr, const char* name, int32_t x, int32_t y) {
        lv_obj_t* n = make_label(scr, &lv_font_montserrat_14, kDim);
        lv_label_set_text(n, name);
        place(n, {x, y - 12});
        lv_obj_t* v = make_label(scr, &lv_font_montserrat_28, kText);
        lv_obj_set_width(v, 90);
        lv_obj_set_pos(v, x - 45, y + 2);
        return v;
    }

    static void draw_cb(lv_event_t* e) { static_cast<BodyPage*>(lv_event_get_user_data(e))->draw(painter_for(e)); }

    void draw(const Painter& p) {
        const Palette& pal = palette();
        const comms::Telemetry& tm = t();
        const lv_point_t c = {kC, 200};
        constexpr int32_t R = 92;
        const float pitch = tm.has_attitude ? tm.pitch : 0;
        const float roll = tm.has_attitude ? tm.roll : 0;

        draw_attitude(p, c, R, pitch, roll);

        // Roll scale above the disc, and its pointer.
        p.arc(c, 106, 2, -40, 40, kTickMinor);
        for (int a = -30; a <= 30; a += 10) p.line(polar(c, float(a), 106), polar(c, float(a), a % 30 ? 98 : 94), kTickMajor, 2);
        const lv_point_t tip = polar(c, roll, 108), l = polar(polar(c, roll, 118), roll - 90, 6),
                         r = polar(polar(c, roll, 118), roll + 90, 6);
        p.triangle(tip, l, r, pal.title);

    }

    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* pitch_ = nullptr;
    lv_obj_t* roll_ = nullptr;
    lv_obj_t* cells_[4] = {};
};

}  // namespace

ChainPtr make_roz_run(board::Board& b, comms::Robot& robot, const std::string& mission) {
    auto session = std::make_shared<RunSession>(b, robot, mission);
    return std::make_shared<WindowChain>(
        mission + " run", std::vector<WindowPtr>{std::make_shared<RadarPage>(mission, session),
                                                 std::make_shared<MapPage>(mission + " map", session),
                                                 std::make_shared<BodyPage>(mission + " body", session)});
}

}  // namespace ui
