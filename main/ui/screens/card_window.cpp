#include "ui/screens/card_window.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <utility>

#include "esp_log.h"
#include "ui/backdrop.h"
#include "ui/info_overlay.h"
#include "ui/sprites.h"
#include "ui/theme.h"

namespace ui {

using namespace draw;

namespace {

constexpr const char* TAG = "cards";
constexpr uint32_t kRefreshMs = 1000;

// Layout, from the design canvas (480 x 480).
constexpr lv_point_t kDial = {240, 206};
constexpr int32_t kDialR = 122;
constexpr int32_t kCaptionY = 48;
constexpr int32_t kLabelY = 362;
constexpr int32_t kStatusY = 404;
constexpr lv_area_t kDialBox = {kDial.x - kDialR - 6, kDial.y - kDialR - 6, kDial.x + kDialR + 6, kDial.y + kDialR + 6};

}  // namespace

void draw_tick_ring(const Painter& p, lv_point_t c, int32_t r, lv_color_t edge) {
    const auto paint = [r, edge](const Painter& q, lv_point_t at) {
        q.disc(at, r, kConeBg, LV_OPA_COVER, 2, edge);
        // Minor ticks every 5 degrees, major every 45.
        for (int a = 0; a < 360; a += 5) {
            const bool major = a % 45 == 0;
            q.line(polar(at, float(a), float(r - (major ? 14 : 10))), polar(at, float(a), float(r - 4)),
                   major ? kTickMajor : kTickMinor, major ? 3 : 2);
        }
    };
    // As a pre-rendered image: 72 lines and a masked disc cost ~10 ms a
    // frame, and the cards redraw the dial on every frame of a swipe.
    char key[32];
    std::snprintf(key, sizeof(key), "tick_ring %d %06x", int(r), unsigned(lv_color_to_u32(edge) & 0xFFFFFF));
    const int32_t size = 2 * r + 3;
    const lv_image_dsc_t* img = sprites::cached(key, size, size, [&](const Painter& q) { paint(q, {r + 1, r + 1}); });
    if (img) {
        p.image(img, {c.x, c.y});
    } else {
        paint(p, c);
    }
}

CardWindow::CardWindow(std::string caption, lv_color_t accent, MenuItem item)
    : Window(item.label), caption_(std::move(caption)), accent_(accent), item_(std::move(item)) {}

CardWindow::~CardWindow() { stop_timer(); }

void CardWindow::build(lv_obj_t* scr) {
    screen_ = scr;
    backdrop::apply(scr, accent_);

    // Only the dial is drawn: its canvas covers just the dial (and the rim it
    // lights when pressed), so a refresh redraws that and not the screen.
    canvas_ = make_canvas(
        scr, [](lv_event_t* e) { static_cast<CardWindow*>(lv_event_get_user_data(e))->draw(e); }, this);
    lv_obj_set_pos(canvas_, kDialBox.x1, kDialBox.y1);
    lv_obj_set_size(canvas_, lv_area_get_width(&kDialBox), lv_area_get_height(&kDialBox));

    lv_obj_t* caption = make_label(scr, &lv_font_montserrat_14, kDim);
    lv_obj_set_style_text_letter_space(caption, 5, 0);
    lv_label_set_text(caption, caption_.c_str());
    place(caption, {240, kCaptionY});

    lv_obj_t* label = make_label(scr, &lv_font_montserrat_40, kText);
    lv_obj_set_style_text_letter_space(label, 3, 0);
    lv_label_set_text(label, item_.label.c_str());
    lv_obj_update_layout(label);
    if (lv_obj_get_width(label) > 340) lv_obj_set_style_text_font(label, &lv_font_montserrat_28, 0);
    place(label, {240, kLabelY});
    // With a description, the label can be tapped for it: a dim "i" says so.
    if (!item_.info.empty()) make_info_glyph(scr, {240 + lv_obj_get_width(label) / 2 + 20, kLabelY + 2}, kDim);

    status_ = make_label(scr, &lv_font_montserrat_20, tint(accent_));
    lv_obj_set_width(status_, 360);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(status_, "");
    place(status_, {240, kStatusY});

    // The whole card is the button. Pressing lights the dial's rim.
    lv_obj_set_clickable(scr, true);
    auto repaint = [](lv_event_t* e) { lv_obj_invalidate(static_cast<CardWindow*>(lv_event_get_user_data(e))->canvas_); };
    lv_obj_add_event_cb(scr, repaint, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(scr, repaint, LV_EVENT_RELEASED, this);
    lv_obj_add_event_cb(scr, repaint, LV_EVENT_PRESS_LOST, this);
    lv_obj_add_event_cb(
        scr,
        [](lv_event_t* e) {
            auto* self = static_cast<CardWindow*>(lv_event_get_user_data(e));
            lv_point_t pt = {0, 0};
            if (lv_indev_t* in = lv_indev_active()) lv_indev_get_point(in, &pt);
            if (!self->item_.info.empty() && std::abs(pt.y - kLabelY) <= 32 && std::abs(pt.x - 240) <= 170) {
                self->info_ = show_info(self->screen_, self->item_.label, self->item_.info, self->accent_);
                lv_obj_add_event_cb(
                    self->info_,
                    [](lv_event_t* e2) { static_cast<CardWindow*>(lv_event_get_user_data(e2))->info_ = nullptr; },
                    LV_EVENT_DELETE, self);
                return;
            }
            if (self->item_.action) {
                self->item_.action();
            } else {
                ESP_LOGI(TAG, "%s: %s not ported yet", self->caption_.c_str(), self->item_.label.c_str());
            }
        },
        LV_EVENT_CLICKED, this);
}

void CardWindow::draw(lv_event_t* e) {
    // In screen coordinates: shift the origin back by the canvas's position.
    Painter p = painter_for(e);
    p.o.x -= kDialBox.x1;
    p.o.y -= kDialBox.y1;
    const bool pressed = lv_obj_has_state(screen_, LV_STATE_PRESSED);
    draw_tick_ring(p, kDial, kDialR, pressed ? accent_ : kRing);
    if (pressed) p.ring(kDial, kDialR + 3, 4, accent_);
    if (item_.preview) item_.preview(p, kDial, accent_);
}

void CardWindow::refresh() {
    if (!status_) return;
    if (item_.status) {
        const CardStatus s = item_.status(accent_);
        set_text(status_, s.text.c_str());
        set_text_color(status_, s.color);
    }
    // A live preview: redraw the dial when its data may have changed.
    if (item_.preview.version) {
        const uint32_t v = item_.preview.version();
        if (v != preview_version_) {
            preview_version_ = v;
            lv_obj_invalidate(canvas_);
        }
    }
}

void CardWindow::on_activate() {
    refresh();
    if (!timer_) {
        timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<CardWindow*>(lv_timer_get_user_data(t))->refresh(); },
                                 kRefreshMs, this);
    }
}

void CardWindow::on_deactivate() {
    stop_timer();
    if (info_) lv_obj_delete(info_);  // (it resets the modal flag and info_)
}

void CardWindow::on_screensaver(bool active) {
    if (active) {
        stop_timer();
    } else {
        on_activate();
    }
}

void CardWindow::stop_timer() {
    if (timer_) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
}

ChainPtr make_card_chain(const std::string& name, const std::string& caption, lv_color_t accent,
                         const std::vector<MenuItem>& items) {
    std::vector<WindowPtr> cards;
    for (const MenuItem& item : items) cards.push_back(std::make_shared<CardWindow>(caption, accent, item));
    return std::make_shared<WindowChain>(name, std::move(cards));
}

}  // namespace ui
