// Roz's SERVOS screen (see roz_sensors.h), on a SensorSession that asks Roz
// for servo packets every 200 ms rather than the SENSORS screen's 500 ms:
//
//   1. Roz from above, posed from its servos. Each part (the four legs, the
//      head, the tail) has a soft outline in the colour of its hottest servo;
//      tap one.
//   2. That part, posed live: a leg from outside (its femur and tibia bend
//      it), the head's yaw from above and pitch from the side, the tail from
//      above. The six part pages are one chain, so you can swipe between
//      them. Each has a torque button for just that part.
//   3. Tap a servo: its own page (position, temperature, voltage, load,
//      torque). Swiping there moves through the part's other servos.
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "esp_log.h"
#include "ui/screens/roz_body.h"
#include "ui/screens/roz_page.h"
#include "ui/screens/roz_sensors.h"

namespace ui {

using namespace rozpage;
using namespace roz_body;

namespace {

constexpr const char* TAG = "roz";
constexpr uint32_t kServosMs = 200;

// A servo answered if it reported a voltage (Roz sends zeros, position -1, if not).
bool answered(const RozServos& sv, int i) { return sv.has && sv.volts[i] > 0; }
// Its position, if Roz sent one.
bool has_position(const RozServos& sv, int id) { return answered(sv, id - 1) && sv.has_pos && sv.pos[id - 1] >= 0; }

std::string upper(const char* s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// "#RRGGBB text#" for a recoloured label.
std::string colored(lv_color_t c, const char* text) {
    const lv_color32_t v = lv_color_to_32(c, LV_OPA_COVER);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X %s#", v.red, v.green, v.blue, text);
    return buf;
}

// ---- the parts: four legs, the head and the tail ----

constexpr int kParts = 6;
constexpr int kHead = 4, kTail = 5;
struct Part {
    const char* name;   // the outline's label
    const char* title;  // its page's
    const char* lower;  // a servo page's caption
    int ids[3];
    int count;
};
constexpr Part kPart[kParts] = {
    {"LF", "LF LEG", "front left leg", {1, 3, 5}, 3},  {"RF", "RF LEG", "front right leg", {2, 4, 6}, 3},
    {"LR", "LR LEG", "rear left leg", {7, 9, 11}, 3},  {"RR", "RR LEG", "rear right leg", {8, 10, 12}, 3},
    {"HEAD", "HEAD", "head", {13, 16, 0}, 2},          {"TAIL", "TAIL", "tail", {14, 15, 0}, 2},
};

// The part's hottest servo, or -1 if none answered.
int hottest(const RozServos& sv, int part) {
    int hot = -1;
    for (int k = 0; k < kPart[part].count; ++k) {
        const int i = kPart[part].ids[k] - 1;
        if (answered(sv, i)) hot = std::max(hot, sv.temp[i]);
    }
    return hot;
}

bool part_torque(const RozServos& sv, int part) {
    for (int k = 0; k < kPart[part].count; ++k) {
        const int i = kPart[part].ids[k] - 1;
        if (answered(sv, i) && sv.torque[i]) return true;
    }
    return false;
}

bool part_answered(const RozServos& sv, int part) {
    for (int k = 0; k < kPart[part].count; ++k)
        if (answered(sv, kPart[part].ids[k] - 1)) return true;
    return false;
}

// Relax a part if any of it holds, else hold all of it where it is.
void toggle_part_torque(SensorSession& session, int part) {
    const bool on = !part_torque(session.servos(), part);
    for (int k = 0; k < kPart[part].count; ++k) session.set_torque(kPart[part].ids[k], on);
}

// Roz's 7 pose servos: from the sensors packet (10 Hz), or failing that the
// servos packet; nullptr for Roz at rest.
const std::array<int, 7>* pose7(const SensorSession& session, std::array<int, 7>& tmp) {
    if (session.sensors().has_pose) return &session.sensors().pose;
    return pose_from_servos(session.servos(), tmp) ? &tmp : nullptr;
}

ChainPtr make_servo_pages(std::shared_ptr<SensorSession> session, int part, int start);
ChainPtr make_part_pages(std::shared_ptr<SensorSession> session, int start);

float seg_distance(lv_point_t p, lv_point_t a, lv_point_t b) {
    const float dx = float(b.x - a.x), dy = float(b.y - a.y);
    const float len2 = dx * dx + dy * dy;
    float t = len2 > 0 ? (float(p.x - a.x) * dx + float(p.y - a.y) * dy) / len2 : 0;
    t = std::clamp(t, 0.0f, 1.0f);
    const float ex = float(a.x) + t * dx - float(p.x), ey = float(a.y) + t * dy - float(p.y);
    return std::sqrt(ex * ex + ey * ey);
}

lv_point_t indev_point() {
    lv_point_t p = {0, 0};
    if (lv_indev_t* in = lv_indev_active()) lv_indev_get_point(in, &p);
    return p;
}

// A servo's tap target: a soft ring round a dot, filled while it holds.
void draw_target(const Painter& p, lv_point_t c, const RozServos& sv, int id) {
    const bool ok = answered(sv, id - 1);
    const lv_color_t col = ok ? temp_color(sv.temp[id - 1]) : kDim;
    p.disc(c, 22, col, LV_OPA_20);
    p.ring(c, 22, 2, col, LV_OPA_60);
    p.disc(c, 9, ok && sv.torque[id - 1] ? col : kConeBg, LV_OPA_COVER, 3, col);
}

// A transparent, clickable object over `a` (screen coordinates).
lv_obj_t* make_hit(lv_obj_t* scr, lv_area_t a, lv_event_cb_t cb, void* user) {
    lv_obj_t* o = lv_obj_create(scr);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, a.x1, a.y1);
    lv_obj_set_size(o, a.x2 - a.x1, a.y2 - a.y1);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, true);
    lv_obj_add_event_cb(o, cb, LV_EVENT_ALL, user);
    return o;
}

lv_obj_t* make_canvas_at(lv_obj_t* scr, lv_area_t a, lv_event_cb_t cb, void* user) {
    lv_obj_t* o = make_canvas(scr, cb, user);
    lv_obj_set_pos(o, a.x1, a.y1);
    lv_obj_set_size(o, a.x2 - a.x1, a.y2 - a.y1);
    return o;
}

// A Painter that takes screen coordinates on a canvas placed at `a`.
Painter on_screen(Painter p, lv_area_t a) { return {p.layer, {p.o.x - a.x1, p.o.y - a.y1}}; }

// A part page's or the pick page's torque button: label from the state.
lv_obj_t* make_torque_button(lv_obj_t* scr, int32_t y, lv_event_cb_t cb, void* user, lv_obj_t** label) {
    return make_button(scr, "RELAX", 160, 38, y, cb, user, label);
}

// ---- 1. pick a part: Roz from above ----

class PickPage : public SensorPage {
public:
    using SensorPage::SensorPage;

protected:
    static constexpr float kS = roz_pose_geom::kPxPerMm;
    static constexpr float kAreaTop = 64, kAreaBottom = 364;
    static constexpr lv_area_t kRegion = {40, 50, 440, 370};

    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        canvas_ = make_canvas_at(scr, kRegion, &PickPage::draw_cb, this);
        core_ = lv_image_create(scr);
        lv_image_set_src(core_, &roz_pose_core);
        head_ = lv_image_create(scr);
        lv_image_set_src(head_, &roz_pose_head);
        lv_image_set_pivot(head_, int32_t(std::lround(roz_pose_geom::kHeadPivotX)),
                           int32_t(std::lround(roz_pose_geom::kHeadPivotY)));
        lv_image_set_antialias(head_, true);
        make_hit(scr, kRegion, &PickPage::hit_cb, this);
        make_title(scr, "SERVOS");
        for (int i = 0; i < kParts; ++i) {
            labels_[i] = make_label(scr, &lv_font_montserrat_20, pal.label);
            lv_label_set_recolor(labels_[i], true);
            lv_obj_set_style_text_align(labels_[i], LV_TEXT_ALIGN_LEFT, 0);
        }
        hint_ = make_note(scr, "tap a leg, the head or the tail", 372);
        make_button(
            scr, "RELAX ALL", 150, 38, 396,
            [](lv_event_t* e) {
                auto* self = static_cast<PickPage*>(lv_event_get_user_data(e));
                self->session().set_torque(!self->session().any_torque());
                self->refresh_page();
            },
            this, &torque_label_);
    }

    void refresh_page() override {
        const RozServos& sv = session().servos();
        std::array<int, 7> tmp;
        pose_ = pose_from(pose7(session(), tmp));
        // Ease the drawing's centre toward the pose's bounding box.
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

        // Labels: one per part.
        for (int i = 0; i < kParts; ++i) {
            const int hot = hottest(sv, i);
            char t[8];
            std::snprintf(t, sizeof(t), "%d\xC2\xB0", hot);
            const std::string text = colored(palette().label, kPart[i].name) + " " +
                                     (hot < 0 ? colored(kDim, "--") : colored(temp_color(hot), t));
            set_text(labels_[i], text.c_str());
            lv_obj_update_layout(labels_[i]);
            const int32_t w = lv_obj_get_width(labels_[i]), h = lv_obj_get_height(labels_[i]);
            // Fixed places round the drawing, whatever the pose (lying down, the parts bunch up):
            // the legs in the corners, the head above, the tail at the bottom right.
            static constexpr lv_point_t kSlot[kParts] = {{150, 150}, {330, 150}, {150, 290},
                                                         {330, 290}, {240, 80}, {266, 336}};
            const lv_point_t at = kSlot[i];
            const int32_t x = i == kHead ? at.x - w / 2 : (i == 0 || i == 2) ? at.x - w : at.x;
            const int32_t y = i == kHead || i == kTail ? at.y : at.y - h / 2;
            lv_obj_set_pos(labels_[i], x, y);
        }
        set_text(torque_label_, session().any_torque() || !sv.has ? "RELAX ALL" : "TORQUE ON");

        std::vector<int32_t> sig = {c0.x, c0.y, pressed_};
        for (int i = 0; i < 4; ++i) {
            const lv_point_t f = screen(pose_.foot[i]);
            sig.push_back(f.x), sig.push_back(f.y);
        }
        for (const Vec v : {pose_.tail_joint, pose_.tail_tip}) {
            const lv_point_t q = screen(v);
            sig.push_back(q.x), sig.push_back(q.y);
        }
        sig.push_back(int32_t(std::lround(pose_.head_yaw * 10)));
        for (int i = 0; i < kParts; ++i) {
            const int hot = hottest(sv, i);
            sig.push_back(hot < 0 ? 0 : int32_t(lv_color_to_u32(temp_color(hot))));
        }
        if (changed(drawn_, std::move(sig))) lv_obj_invalidate(canvas_);
    }

private:
    lv_point_t screen(Vec v) const {
        return {int32_t(std::lround(cx_ + v.y * kS)), int32_t(std::lround(cy_ - v.x * kS))};
    }

    // Each part's outline, as a polyline on screen, and how wide it is.
    int32_t outline(int part, std::vector<lv_point_t>& pts) const {
        pts.clear();
        if (part < 4) {
            pts = {screen(pose_.hip[part]), screen(pose_.foot[part])};
            return 40;
        }
        if (part == kHead) {
            pts = {screen(turn({140, 0}, kNeck, pose_.head_yaw)), screen(turn({285, 0}, kNeck, pose_.head_yaw))};
            return 76;
        }
        pts = {screen({-110, 0}), screen(pose_.tail_joint), screen(pose_.tail_tip)};
        return 40;
    }

    int part_at(lv_point_t p) const {
        int best = -1;
        float best_d = 1e9f;
        std::vector<lv_point_t> pts;
        for (int i = 0; i < kParts; ++i) {
            const int32_t w = outline(i, pts);
            for (size_t k = 1; k < pts.size(); ++k) {
                const float d = seg_distance(p, pts[k - 1], pts[k]);
                if (d <= float(w) / 2 + 10 && d < best_d) best = i, best_d = d;
            }
        }
        return best;
    }

    void bar(const Painter& p, Vec a, Vec b, float w, lv_color_t fill, const lv_color_t* edge = nullptr) const {
        const int32_t px = std::max<int32_t>(1, int32_t(std::lround(w * kS)));
        if (edge) p.line(screen(a), screen(b), *edge, px + 2);
        p.line(screen(a), screen(b), fill, px);
    }

    static void draw_cb(lv_event_t* e) {
        static_cast<PickPage*>(lv_event_get_user_data(e))->draw(on_screen(painter_for(e), kRegion));
    }

    void draw(const Painter& p) const {
        const RozServos& sv = const_cast<PickPage*>(this)->session().servos();
        std::vector<lv_point_t> pts;
        for (int i = 0; i < kParts; ++i) {
            const int hot = hottest(sv, i);
            const lv_color_t col = hot < 0 ? kDim : temp_color(hot);
            const int32_t w = outline(i, pts);
            p.polyline(pts, col, w, i == pressed_ ? LV_OPA_40 : LV_OPA_20);
        }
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

    static void hit_cb(lv_event_t* e) {
        auto* self = static_cast<PickPage*>(lv_event_get_user_data(e));
        const lv_event_code_t code = lv_event_get_code(e);
        if (code == LV_EVENT_PRESSED) {
            self->pressed_ = self->part_at(indev_point());
        } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
            self->pressed_ = -1;
        } else if (code == LV_EVENT_CLICKED) {
            const int part = self->part_at(indev_point());
            self->pressed_ = -1;
            if (part >= 0) {
                ESP_LOGI(TAG, "servos: %s", kPart[part].title);
                Navigator::get().push(make_part_pages(self->session_ptr(), part));
            }
        } else {
            return;
        }
        self->refresh_page();
    }

    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* core_ = nullptr;
    lv_obj_t* head_ = nullptr;
    lv_obj_t* labels_[kParts] = {};
    lv_obj_t* hint_ = nullptr;
    lv_obj_t* torque_label_ = nullptr;
    Pose pose_;
    std::vector<int32_t> drawn_;
    int pressed_ = -1;
    bool placed_ = false;
    float cx_ = kC, cy_ = kC;
};

// ---- 2. a part's page: shared by the leg, head and tail pages ----

class PartPage : public SensorPage {
public:
    PartPage(int part, std::shared_ptr<SensorSession> session)
        : SensorPage(kPart[part].title, std::move(session)), part_(part) {}

protected:
    // Subclasses: build_part(scr) and refresh_part(); servo_at(point) for taps on the drawing.
    virtual void build_part(lv_obj_t* scr) = 0;
    virtual void refresh_part() = 0;
    virtual int servo_at(lv_point_t) const { return 0; }

    void build_page(lv_obj_t* scr) override {
        build_part(scr);
        make_title(scr, kPart[part_].title);
        make_note(scr, "tap a servo", 354);
        torque_btn_ = make_torque_button(
            scr, 380,
            [](lv_event_t* e) {
                auto* self = static_cast<PartPage*>(lv_event_get_user_data(e));
                toggle_part_torque(self->session(), self->part_);
                self->refresh_page();
            },
            this, &torque_label_);
    }

    void refresh_page() override {
        refresh_part();
        const RozServos& sv = session().servos();
        lv_obj_set_state(torque_btn_, LV_STATE_DISABLED, !part_answered(sv, part_));
        const char* relax = part_ < 4 ? "RELAX LEG" : part_ == kHead ? "RELAX HEAD" : "RELAX TAIL";
        set_text(torque_label_, part_torque(sv, part_) || !sv.has ? relax : "TORQUE ON");
    }

    // Open servo `id`'s page, in a chain of this part's servos.
    void open_servo(int id) {
        for (int k = 0; k < kPart[part_].count; ++k) {
            if (kPart[part_].ids[k] == id) {
                ESP_LOGI(TAG, "servo %d (%s)", id, kJoints[id - 1].name);
                Navigator::get().push(make_servo_pages(session_ptr(), part_, k));
                return;
            }
        }
    }

    // A clickable canvas over `a`: taps on it go to servo_at().
    lv_obj_t* make_drawing(lv_obj_t* scr, lv_area_t a, lv_event_cb_t draw_cb) {
        lv_obj_t* o = make_canvas_at(scr, a, draw_cb, this);
        lv_obj_set_clickable(o, true);
        lv_obj_add_event_cb(
            o,
            [](lv_event_t* e) {
                auto* self = static_cast<PartPage*>(lv_event_get_user_data(e));
                const int id = self->servo_at(indev_point());
                if (id) self->open_servo(id);
            },
            LV_EVENT_CLICKED, this);
        return o;
    }

    // A tile that opens servo `id` (a cell, or the head's views).
    lv_obj_t* make_tile(lv_obj_t* scr, int id, lv_area_t a, int32_t radius) {
        lv_obj_t* t = lv_obj_create(scr);
        lv_obj_remove_style_all(t);
        lv_obj_set_pos(t, a.x1, a.y1);
        lv_obj_set_size(t, a.x2 - a.x1, a.y2 - a.y1);
        lv_obj_set_style_radius(t, radius, 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(t, kConeBg, 0);
        lv_obj_set_style_border_width(t, 2, 0);
        lv_obj_set_style_border_color(t, kConeBgEdge, 0);
        lv_obj_set_style_border_color(t, palette().label, LV_STATE_PRESSED);
        lv_obj_set_scrollable(t, false);
        lv_obj_set_clickable(t, true);
        lv_obj_set_user_data(t, reinterpret_cast<void*>(intptr_t(id)));
        lv_obj_add_event_cb(
            t,
            [](lv_event_t* e) {
                auto* self = static_cast<PartPage*>(lv_event_get_user_data(e));
                self->open_servo(int(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(e)))));
            },
            LV_EVENT_CLICKED, this);
        return t;
    }

    // "COXA 41°" and "+22°" style text for servo `id`.
    std::string temp_text(int id) const {
        const RozServos& sv = const_cast<PartPage*>(this)->session().servos();
        if (!answered(sv, id - 1)) return colored(kDim, sv.has ? "none" : "--");
        char t[8];
        std::snprintf(t, sizeof(t), "%d\xC2\xB0", sv.temp[id - 1]);
        return colored(temp_color(sv.temp[id - 1]), t);
    }

    const RozServos& servos() const { return const_cast<PartPage*>(this)->session().servos(); }

    int part_;
    lv_obj_t* torque_btn_ = nullptr;
    lv_obj_t* torque_label_ = nullptr;
};

// ---- a leg, square on to its own plane, from outside ----

class LegPage : public PartPage {
public:
    LegPage(int leg, std::shared_ptr<SensorSession> session) : PartPage(leg, std::move(session)), leg_(kLegs[leg]) {}

protected:
    static constexpr float kK = 1.0f;  // px per mm
    static constexpr lv_area_t kRegion = {30, 50, 450, 266};

    // +1: the leg reaches right on screen (a right leg), -1: left.
    int out() const { return leg_.y_sign > 0 ? 1 : -1; }
    lv_point_t hip() const { return {kC - out() * 100, 156}; }
    lv_point_t side(float x, float y) const {
        const lv_point_t h = hip();
        return {h.x + int32_t(std::lround(float(out()) * x * kK)), h.y - int32_t(std::lround(y * kK))};
    }

    void build_part(lv_obj_t* scr) override {
        canvas_ = make_drawing(scr, kRegion, &LegPage::draw_cb);
        subtitle_ = make_note(scr, (std::string(leg_.long_name) + ", from outside").c_str(), 62);
        // A cell per servo, in the order they sit across the screen.
        static const char* kNames[3] = {"COXA", "FEMUR", "TIBIA"};
        for (int n = 0; n < 3; ++n) {
            const int k = out() > 0 ? n : 2 - n;
            const int32_t x = kC + (n - 1) * 112;
            lv_obj_t* t = make_tile(scr, leg_.ids[k], {x - 52, 268, x + 52, 344}, 10);
            lv_obj_t* name = make_label(t, &lv_font_montserrat_14, palette().label);
            lv_label_set_text(name, kNames[k]);
            lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 4);
            temp_[k] = make_label(t, &lv_font_montserrat_20, kText);
            lv_label_set_recolor(temp_[k], true);
            lv_obj_align(temp_[k], LV_ALIGN_TOP_MID, 0, 22);
            angle_[k] = make_label(t, &lv_font_montserrat_14, kDim);
            lv_obj_align(angle_[k], LV_ALIGN_TOP_MID, 0, 48);
        }
    }

    void refresh_part() override {
        const RozServos& sv = servos();
        lv_obj_set_hidden(subtitle_, !session().fresh());
        // Coxa from the servos packet, else the sensors packet's pose; femur and tibia at rest if
        // Roz sends no positions.
        coxa_ = kRestCoxa;
        if (has_position(sv, leg_.ids[0])) {
            coxa_ = joint_angle(leg_.ids[0], sv.pos[leg_.ids[0] - 1]);
        } else if (s().has_pose) {
            coxa_ = joint_angle(leg_.ids[0], s().pose[part_]);
        }
        const bool fp = has_position(sv, leg_.ids[1]), tp = has_position(sv, leg_.ids[2]);
        const float femur = fp ? joint_angle(leg_.ids[1], sv.pos[leg_.ids[1] - 1]) : kRestFemur;
        const float tibia = tp ? joint_angle(leg_.ids[2], sv.pos[leg_.ids[2] - 1]) : kRestTibia;
        leg_side_ = leg_side(femur, tibia);
        for (int k = 0; k < 3; ++k) {
            set_text(temp_[k], temp_text(leg_.ids[k]).c_str());
            char buf[16];
            const int id = leg_.ids[k];
            if (has_position(sv, id)) {
                std::snprintf(buf, sizeof(buf), "%+.0f\xC2\xB0", joint_angle(id, sv.pos[id - 1]) / kDegToRad);
            } else {
                std::snprintf(buf, sizeof(buf), "--");
            }
            set_text(angle_[k], buf);
        }

        std::vector<int32_t> sig;
        for (const lv_point_t q : joints()) sig.push_back(q.x), sig.push_back(q.y);
        const lv_point_t f = side(leg_side_.cx, leg_side_.cy);
        sig.push_back(f.x), sig.push_back(f.y);
        sig.push_back(int32_t(std::lround(coxa_ * 100)));
        for (int k = 0; k < 3; ++k) {
            const int i = leg_.ids[k] - 1;
            sig.push_back(answered(sv, i) ? int32_t(lv_color_to_u32(temp_color(sv.temp[i]))) : 0);
            sig.push_back(answered(sv, i) && sv.torque[i]);
        }
        if (changed(drawn_, std::move(sig))) lv_obj_invalidate(canvas_);
    }

    int servo_at(lv_point_t p) const override {
        const std::array<lv_point_t, 3> j = joints();
        int best = 0;
        float best_d = 30;
        for (int k = 0; k < 3; ++k) {
            const float d = std::hypot(float(p.x - j[k].x), float(p.y - j[k].y));
            if (d < best_d) best = leg_.ids[k], best_d = d;
        }
        return best;
    }

private:
    std::array<lv_point_t, 3> joints() const {
        return {side(0, 0), side(leg_side_.ax, leg_side_.ay), side(leg_side_.bx, leg_side_.by)};
    }

    void bar(const Painter& p, float x0, float y0, float x1, float y1, int32_t w, lv_color_t fill,
             const lv_color_t* edge = nullptr) const {
        if (edge) p.line(side(x0, y0), side(x1, y1), *edge, w + 2);
        p.line(side(x0, y0), side(x1, y1), fill, w);
    }

    static void draw_cb(lv_event_t* e) {
        static_cast<LegPage*>(lv_event_get_user_data(e))->draw(on_screen(painter_for(e), kRegion));
    }

    void draw(const Painter& p) const {
        const RozServos& sv = servos();
        const LegSide& l = leg_side_;
        const lv_point_t h = hip();
        // The body's edge: the chassis plate and the capsule, running off toward the far side.
        const int32_t o = out(), bx = h.x - o * 16;
        p.line({bx, h.y - 1}, {bx - o * 170, h.y - 1}, kShellEdge, 48);
        p.line({bx, h.y - 1}, {bx - o * 170, h.y - 1}, kPlate, 44);
        p.line({bx + o * 4, h.y - 29}, {bx - o * 170, h.y - 29}, kShellEdge, 24);
        p.line({bx + o * 4, h.y - 29}, {bx - o * 170, h.y - 29}, kShell, 21);
        // The floor: under the foot, or the belly if Roz is lying on it.
        const int32_t gy = std::max(side(l.cx, l.cy).y, h.y + 24) + 6;
        p.dashed_line({64, gy}, {416, gy}, kConeBgEdge, 2, 6, 6);
        // Coxa servo, femur servo, tibia servo and the foot.
        const auto at = [&](float t, float x0, float y0, float x1, float y1) {
            return std::pair<float, float>{x0 + (x1 - x0) * t, y0 + (y1 - y0) * t};
        };
        bar(p, 0, 0, l.ax, l.ay, 28, kServo, &kEdge);
        {
            const auto [x0, y0] = at(0.7f, 0, 0, l.ax, l.ay);
            const auto [x1, y1] = at(0.15f, l.ax, l.ay, l.bx, l.by);
            bar(p, x0, y0, x1, y1, 18, kBracket);
        }
        bar(p, l.ax, l.ay, l.bx, l.by, 28, kServo, &kEdge);
        {
            const auto [x0, y0] = at(0.85f, l.ax, l.ay, l.bx, l.by);
            const auto [x1, y1] = at(0.15f, l.bx, l.by, l.cx, l.cy);
            bar(p, x0, y0, x1, y1, 18, kBracket);
        }
        {
            const auto [x1, y1] = at(0.8f, l.bx, l.by, l.cx, l.cy);
            bar(p, l.bx, l.by, x1, y1, 24, kServo, &kEdge);
            const auto [x0, y0] = at(0.75f, l.bx, l.by, l.cx, l.cy);
            bar(p, x0, y0, l.cx, l.cy, 11, kPlate, &kEdge);
        }
        p.disc(side(l.cx, l.cy), 7, kShell, LV_OPA_COVER, 2, kShellEdge);
        const std::array<lv_point_t, 3> j = joints();
        for (int k = 0; k < 3; ++k) draw_target(p, j[k], sv, leg_.ids[k]);

        // Inset over the body: the coxa from above (it turns about a vertical axis). The body's
        // corner, then the leg's direction: straight out at 0, toward the leg's end of Roz for +.
        const lv_point_t c = {h.x - o * 40, 88};
        constexpr int32_t kR = 24;
        p.disc(c, kR + 6, kConeBg, LV_OPA_COVER, 2, kConeBgEdge);
        p.line(c, {c.x - o * (kR + 2), c.y}, kPlate, 20, LV_OPA_70);
        const lv_point_t tip = {c.x + int32_t(std::lround(float(o * kR) * std::cos(coxa_))),
                                c.y - int32_t(std::lround(float(leg_.x_sign * kR) * std::sin(coxa_)))};
        p.line(c, tip, kEdge, 6);
        const int ci = leg_.ids[0] - 1;
        p.disc(c, 4, answered(sv, ci) ? temp_color(sv.temp[ci]) : kDim);
    }

    const Leg& leg_;
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* subtitle_ = nullptr;
    lv_obj_t* temp_[3] = {};
    lv_obj_t* angle_[3] = {};
    LegSide leg_side_ = leg_side(kRestFemur, kRestTibia);
    float coxa_ = kRestCoxa;
    std::vector<int32_t> drawn_;
};

// ---- the head: yaw from above, pitch from the right side ----

class HeadPage : public PartPage {
public:
    HeadPage(std::shared_ptr<SensorSession> session) : PartPage(kHead, std::move(session)) {}

protected:
    static constexpr lv_point_t kYawTile = {146, 206}, kPitchTile = {334, 206};
    static constexpr int32_t kTileR = 96;
    static constexpr float kS = 0.5f;                  // px per mm, from above
    static constexpr lv_point_t kPivot = {146, 262};   // the neck's base (yaw axis) on screen
    static constexpr lv_point_t kPitchAxis = {318, 214};
    static constexpr lv_area_t kRegion = {48, 108, 432, 304};

    void build_part(lv_obj_t* scr) override {
        for (const lv_point_t c : {kYawTile, kPitchTile}) {
            make_tile(scr, c.x == kYawTile.x ? 13 : 16, {c.x - kTileR, c.y - kTileR, c.x + kTileR, c.y + kTileR},
                      LV_RADIUS_CIRCLE);
        }
        canvas_ = make_canvas_at(scr, kRegion, &HeadPage::draw_cb, this);
        head_ = lv_image_create(scr);
        lv_image_set_src(head_, &roz_pose_head);
        lv_image_set_pivot(head_, int32_t(std::lround(roz_pose_geom::kHeadPivotX)),
                           int32_t(std::lround(roz_pose_geom::kHeadPivotY)));
        lv_image_set_scale(head_, uint32_t(std::lround(256 * kS / roz_pose_geom::kPxPerMm)));
        lv_image_set_antialias(head_, true);
        lv_obj_set_pos(head_, kPivot.x - int32_t(std::lround(roz_pose_geom::kHeadPivotX)),
                       kPivot.y - int32_t(std::lround(roz_pose_geom::kHeadPivotY)));
        dots_ = make_canvas_at(scr, kRegion, &HeadPage::draw_dots_cb, this);
        subtitle_ = make_note(scr, "from above, from the right", 62);
        for (int k = 0; k < 2; ++k) {
            labels_[k] = make_label(scr, &lv_font_montserrat_14, kDim);
            lv_label_set_recolor(labels_[k], true);
            lv_obj_set_width(labels_[k], 170);
            lv_obj_align(labels_[k], LV_ALIGN_TOP_MID, (k == 0 ? kYawTile.x : kPitchTile.x) - kC, 306);
        }
    }

    void refresh_part() override {
        const RozServos& sv = servos();
        lv_obj_set_hidden(subtitle_, !session().fresh());
        int yaw_pos = 511;
        bool yaw_known = false;
        if (has_position(sv, 13)) {
            yaw_pos = sv.pos[12], yaw_known = true;
        } else if (s().has_pose) {
            yaw_pos = s().pose[4], yaw_known = true;
        }
        yaw_ = -float(yaw_pos - 511) * kDegPerUnit;                       // + = right
        const bool pitch_known = has_position(sv, 16);
        pitch_ = pitch_known ? -float(sv.pos[15] - 511) * kDegPerUnit : 0;  // + = nose up (higher pitches down)
        lv_image_set_rotation(head_, int32_t(std::lround(yaw_ * 10)));

        char buf[96];
        char sub[32];
        if (yaw_known) {
            std::snprintf(sub, sizeof(sub), "%d, %.0f\xC2\xB0 %s", yaw_pos, std::fabs(yaw_), yaw_ < 0 ? "left" : "right");
        } else {
            std::snprintf(sub, sizeof(sub), "--");
        }
        std::snprintf(buf, sizeof(buf), "%s %s\n%s", colored(palette().label, "YAW").c_str(), temp_text(13).c_str(), sub);
        set_text(labels_[0], buf);
        if (pitch_known) {
            std::snprintf(sub, sizeof(sub), "%d, %.0f\xC2\xB0 %s", sv.pos[15], std::fabs(pitch_), pitch_ > 0 ? "up" : "down");
        } else {
            std::snprintf(sub, sizeof(sub), "--");
        }
        std::snprintf(buf, sizeof(buf), "%s %s\n%s", colored(palette().label, "PITCH").c_str(), temp_text(16).c_str(), sub);
        set_text(labels_[1], buf);

        std::vector<int32_t> sig = {int32_t(std::lround(yaw_ * 4)), int32_t(std::lround(pitch_ * 4))};
        for (int id : {13, 16}) {
            const int i = id - 1;
            sig.push_back(answered(sv, i) ? int32_t(lv_color_to_u32(temp_color(sv.temp[i]))) : 0);
            sig.push_back(answered(sv, i) && sv.torque[i]);
        }
        if (changed(drawn_, std::move(sig))) {
            lv_obj_invalidate(canvas_);
            lv_obj_invalidate(dots_);
        }
    }

private:
    lv_point_t above(Vec v) const {
        return {kPivot.x + int32_t(std::lround(v.y * kS)), kPivot.y - int32_t(std::lround((v.x - kNeck.x) * kS))};
    }
    lv_point_t pitched(float x, float y) const {  // head frame from the side: x to the nose, y down
        const float t = -pitch_ * kDegToRad, c = std::cos(t), s = std::sin(t);
        return {kPitchAxis.x + int32_t(std::lround(x * c - y * s)), kPitchAxis.y + int32_t(std::lround(x * s + y * c))};
    }

    static void draw_cb(lv_event_t* e) {
        static_cast<HeadPage*>(lv_event_get_user_data(e))->draw(on_screen(painter_for(e), kRegion));
    }
    // Over the head: straight ahead, an arc out to where the head points, and the yaw servo.
    static void draw_dots_cb(lv_event_t* e) {
        auto* self = static_cast<HeadPage*>(lv_event_get_user_data(e));
        const Painter p = on_screen(painter_for(e), kRegion);
        constexpr int32_t kArcR = 84;
        p.dashed_line(kPivot, {kPivot.x, kPivot.y - kArcR - 8}, kDim, 2, 4, 4);
        if (std::fabs(self->yaw_) >= 1)
            p.arc(kPivot, kArcR + 2, 4, std::min(0.0f, self->yaw_), std::max(0.0f, self->yaw_), palette().label);
        draw_target(p, self->above(turn({150, 0}, kNeck, self->yaw_)), self->servos(), 13);
    }

    void draw(const Painter& p) const {
        // From the right: the front of the body and the neck servo, then the head on its pitch servo.
        const lv_point_t a = kPitchAxis;
        p.line({a.x - 22, a.y + 58}, {a.x + 22, a.y + 58}, kPlate, 30, LV_OPA_60);
        p.line({a.x - 52, a.y + 21}, {a.x, a.y + 21}, kEdge, 28);
        p.line({a.x - 52, a.y + 21}, {a.x, a.y + 21}, kServo, 25);
        p.dashed_line({a.x - 72, a.y}, {a.x + 104, a.y}, kDim, 2, 4, 4);
        p.line(pitched(-30, 0), pitched(72, 0), kEdge, 19);
        p.line(pitched(-30, 0), pitched(72, 0), kHeadPlate, 16);
        p.disc(pitched(84, -1), 4, kEdge);
        draw_target(p, a, servos(), 16);
    }

    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* head_ = nullptr;
    lv_obj_t* dots_ = nullptr;
    lv_obj_t* subtitle_ = nullptr;
    lv_obj_t* labels_[2] = {};
    float yaw_ = 0, pitch_ = 0;
    std::vector<int32_t> drawn_;
};

// ---- the tail, from above ----

class TailPage : public PartPage {
public:
    TailPage(std::shared_ptr<SensorSession> session) : PartPage(kTail, std::move(session)) {}

protected:
    static constexpr float kS = 0.86f;
    static constexpr lv_area_t kRegion = {40, 50, 440, 352};

    void build_part(lv_obj_t* scr) override {
        canvas_ = make_drawing(scr, kRegion, &TailPage::draw_cb);
        subtitle_ = make_note(scr, "from above, head up", 62);
        for (int k = 0; k < 2; ++k) {
            labels_[k] = make_label(scr, &lv_font_montserrat_14, kDim);
            lv_label_set_recolor(labels_[k], true);
            lv_obj_set_style_text_align(labels_[k], LV_TEXT_ALIGN_RIGHT, 0);
        }
    }

    void refresh_part() override {
        const RozServos& sv = servos();
        lv_obj_set_hidden(subtitle_, !session().fresh());
        std::array<int, 7> pose = {0, 0, 0, 0, 511, 511, 511};
        std::array<int, 7> tmp;
        if (const std::array<int, 7>* p7 = pose7(session(), tmp)) pose = *p7;
        int pos[2] = {pose[5], pose[6]};
        bool known[2] = {s().has_pose, s().has_pose};
        for (int k = 0; k < 2; ++k) {
            if (has_position(sv, 14 + k)) pos[k] = sv.pos[13 + k], known[k] = true;
        }
        pose[5] = pos[0], pose[6] = pos[1];
        pose_ = pose_from(known[0] || known[1] ? &pose : nullptr);
        if (!s().has_pose) {  // the rear legs at rest unless the pose came
            const Pose rest = pose_from(nullptr);
            for (int i = 2; i < 4; ++i) pose_.foot[i] = rest.foot[i];
        }
        for (int k = 0; k < 2; ++k) {
            const float b = float(pos[k] - 511) * kDegPerUnit;  // + bends right
            char sub[32];
            if (known[k]) {
                std::snprintf(sub, sizeof(sub), "%d, %.0f\xC2\xB0 %s", pos[k], std::fabs(b), b > 0 ? "right" : "left");
            } else {
                std::snprintf(sub, sizeof(sub), "--");
            }
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%s %s\n%s", colored(palette().label, k == 0 ? "BASE" : "END").c_str(),
                          temp_text(14 + k).c_str(), sub);
            set_text(labels_[k], buf);
            lv_obj_update_layout(labels_[k]);
            const lv_point_t j = joints()[k];
            lv_obj_set_pos(labels_[k], j.x - 34 - lv_obj_get_width(labels_[k]), j.y - 14);
        }

        std::vector<int32_t> sig;
        for (const Vec v : {pose_.tail_joint, pose_.tail_tip, pose_.foot[2], pose_.foot[3]}) {
            const lv_point_t q = screen(v);
            sig.push_back(q.x), sig.push_back(q.y);
        }
        for (int id : {14, 15}) {
            const int i = id - 1;
            sig.push_back(answered(sv, i) ? int32_t(lv_color_to_u32(temp_color(sv.temp[i]))) : 0);
            sig.push_back(answered(sv, i) && sv.torque[i]);
        }
        if (changed(drawn_, std::move(sig))) lv_obj_invalidate(canvas_);
    }

    int servo_at(lv_point_t p) const override {
        const std::array<lv_point_t, 2> j = joints();
        int best = 0;
        float best_d = 34;
        for (int k = 0; k < 2; ++k) {
            const float d = std::hypot(float(p.x - j[k].x), float(p.y - j[k].y));
            if (d < best_d) best = 14 + k, best_d = d;
        }
        return best;
    }

private:
    // Tail Base's servo starts (x -96 mm) at y 112; the body runs up off the top.
    lv_point_t screen(Vec v) const {
        return {kC + int32_t(std::lround(v.y * kS)), 112 + int32_t(std::lround((-96 - v.x) * kS))};
    }
    std::array<lv_point_t, 2> joints() const { return {screen(kTailBase), screen(pose_.tail_joint)}; }

    void bar(const Painter& p, Vec a, Vec b, float w, lv_color_t fill, const lv_color_t* edge = nullptr,
             lv_opa_t opa = LV_OPA_COVER) const {
        const int32_t px = std::max<int32_t>(1, int32_t(std::lround(w * kS)));
        if (edge) p.line(screen(a), screen(b), *edge, px + 2, opa);
        p.line(screen(a), screen(b), fill, px, opa);
    }

    static void draw_cb(lv_event_t* e) {
        static_cast<TailPage*>(lv_event_get_user_data(e))->draw(on_screen(painter_for(e), kRegion));
    }

    void draw(const Painter& p) const {
        // The rear legs, faded.
        constexpr lv_opa_t kFaded = LV_OPA_50;
        for (int i = 2; i < 4; ++i) {
            const Vec h = pose_.hip[i], f = pose_.foot[i];
            bar(p, h, lerp(h, f, 0.45f), 30, kServo, &kEdge, kFaded);
            bar(p, lerp(h, f, 0.55f), f, 30, kServo, &kEdge, kFaded);
        }
        // Straight back, then the tail.
        p.dashed_line(screen(kTailBase), screen({-420, 0}), kDim, 2, 4, 4);
        const Vec j = pose_.tail_joint, t = pose_.tail_tip;
        bar(p, {-96, 0}, kTailBase, 32, kServo, &kEdge);
        bar(p, kTailBase, j, 32, kServo, &kEdge);
        bar(p, j, lerp(j, t, 0.35f), 26, kPlate, &kEdge);
        bar(p, lerp(j, t, 0.35f), t, 11, kPlate, &kEdge);
        p.disc(screen(t), int32_t(std::lround(13 * kS + 0.8f)), kShell, LV_OPA_COVER, 1, kShellEdge);
        const std::array<lv_point_t, 2> jj = joints();
        draw_target(p, jj[0], servos(), 14);
        draw_target(p, jj[1], servos(), 15);
    }

    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* subtitle_ = nullptr;
    lv_obj_t* labels_[2] = {};
    Pose pose_ = pose_from(nullptr);
    std::vector<int32_t> drawn_;
};

// ---- 3. one servo: its position on a 300 degree dial, health, and torque ----

class ServoPage : public SensorPage {
public:
    ServoPage(int id, std::string caption, std::shared_ptr<SensorSession> session)
        : SensorPage(kJoints[id - 1].name, std::move(session)), id_(id), caption_text_(std::move(caption)) {}

protected:
    static constexpr int32_t kDialY = 218, kDialSize = 244;

    void build_page(lv_obj_t* scr) override {
        const Palette& pal = palette();
        make_title(scr, upper(kJoints[id_ - 1].name).c_str());
        caption_ = make_note(scr, caption_text_.c_str(), 64);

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
        char buf[32];
        const bool has_pos = has_position(sv, id_);
        if (has_pos) {
            lv_arc_set_value(arc_, sv.pos[i]);
            std::snprintf(buf, sizeof(buf), "%d", sv.pos[i]);
            set_text(pos_, buf);
            std::snprintf(buf, sizeof(buf), "%+.0f\xC2\xB0 from neutral", joint_angle(id_, sv.pos[i]) / kDegToRad);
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
    std::string caption_text_;
    lv_obj_t* caption_ = nullptr;
    lv_obj_t* arc_ = nullptr;
    lv_obj_t* pos_ = nullptr;
    lv_obj_t* deg_ = nullptr;
    lv_obj_t* stat_[3] = {};
    lv_obj_t* torque_btn_ = nullptr;
    lv_obj_t* torque_label_ = nullptr;
};

ChainPtr make_servo_pages(std::shared_ptr<SensorSession> session, int part, int start) {
    std::vector<WindowPtr> pages;
    const Part& p = kPart[part];
    for (int k = 0; k < p.count; ++k) {
        char caption[48];
        std::snprintf(caption, sizeof(caption), "%s, %d of %d", p.lower, k + 1, p.count);
        pages.push_back(std::make_shared<ServoPage>(p.ids[k], caption, session));
    }
    return std::make_shared<WindowChain>("ROZ servo", std::move(pages), size_t(start));
}

ChainPtr make_part_pages(std::shared_ptr<SensorSession> session, int start) {
    std::vector<WindowPtr> pages;
    for (int i = 0; i < 4; ++i) pages.push_back(std::make_shared<LegPage>(i, session));
    pages.push_back(std::make_shared<HeadPage>(session));
    pages.push_back(std::make_shared<TailPage>(session));
    return std::make_shared<WindowChain>("ROZ part", std::move(pages), size_t(start));
}

}  // namespace

ChainPtr make_roz_servos(board::Board& b, comms::Robot& robot) {
    auto session = std::make_shared<SensorSession>(b, robot, kServosMs);
    return std::make_shared<WindowChain>("ROZ servos",
                                         std::vector<WindowPtr>{std::make_shared<PickPage>("Servos", session)});
}

}  // namespace ui
