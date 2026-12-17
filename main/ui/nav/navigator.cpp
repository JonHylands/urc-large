#include "ui/nav/navigator.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "esp_log.h"
#include "lvgl_port.h"
#include "ui/backdrop.h"
#include "ui/sprites.h"
#include "ui/theme.h"

namespace ui {

namespace {

constexpr const char* TAG = "nav";

constexpr int32_t kSize = 480;
constexpr int32_t kCenter = kSize / 2;

// Edge zones where a swipe may start (the old URC's slider strips, adapted
// to the round panel), and how far it must travel to count.
constexpr int32_t kSideZone = 70;       // px in from left/right edge
constexpr int32_t kSideHalfSpan = 150;  // ± px around the vertical centre
constexpr int32_t kBottomZone = 80;     // px up from the bottom edge
constexpr int32_t kBottomHalfSpan = 130;
constexpr int32_t kTrigger = 70;        // travel along the swipe axis

constexpr uint32_t kAnimMs = 220;
constexpr uint32_t kRetireMs = kAnimMs + 300;
constexpr uint32_t kSaverPollMs = 500;

// Arc angles: LVGL measures clockwise from 3 o'clock.
constexpr int kArcRight[2] = {330, 30};
constexpr int kArcLeft[2] = {150, 210};
constexpr int kArcBottom[2] = {60, 120};
constexpr int32_t kArcWidth = 6;
constexpr int kHoldHalfSpan = 50;  // degrees each side of 6 o'clock when full

// A pre-rendered image, not an lv_arc: on the radar page, redrawing three
// arc widgets under the turning heading ring cost 14 ms a frame.
lv_obj_t* make_edge_arc(lv_obj_t* parent, const int angles[2]) {
    return sprites::arc(parent, {kCenter, kCenter}, kSize / 2, kArcWidth, angles[0], angles[1], palette().scroll,
                        LV_OPA_70, true);
}

lv_obj_t* make_chevron(lv_obj_t* parent, const char* symbol, lv_align_t align, int32_t x, int32_t y) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, symbol);
    lv_obj_set_style_text_color(l, palette().scroll, 0);
    lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
    lv_obj_align(l, align, x, y);
    return l;
}

void set_visible(lv_obj_t* obj, bool visible) {
    if (obj) lv_obj_set_hidden(obj, !visible);
}

}  // namespace

// ---------------------------------------------------------------------------
// WindowChain
// ---------------------------------------------------------------------------

WindowChain::WindowChain(std::string name, std::vector<WindowPtr> windows, size_t start)
    : name_(std::move(name)), windows_(std::move(windows)), index_(start < windows_.size() ? start : 0) {}

void WindowChain::step(int delta) {
    const int n = static_cast<int>(windows_.size());
    if (n == 0) return;
    index_ = static_cast<size_t>(((static_cast<int>(index_) + delta) % n + n) % n);
}

bool WindowChain::select(const Window& w) {
    for (size_t i = 0; i < windows_.size(); ++i) {
        if (windows_[i].get() == &w) {
            index_ = i;
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Navigator
// ---------------------------------------------------------------------------

Navigator& Navigator::get() {
    static Navigator n;
    return n;
}

void Navigator::init(board::Backlight& backlight) {
    backlight_ = &backlight;
    build_chrome();
    lv_timer_create([](lv_timer_t* t) { static_cast<Navigator*>(lv_timer_get_user_data(t))->saver_check(); },
                    kSaverPollMs, this);
    gfx::set_input_filter(
        [this](lv_indev_t* indev, bool pressed, lv_point_t p) { return filter_input(indev, pressed, p); });
}

Window* Navigator::current() const { return stack_.empty() ? nullptr : &stack_.back()->current(); }

WindowChain* Navigator::current_chain() const { return stack_.empty() ? nullptr : stack_.back().get(); }

void Navigator::push(WindowPtr window) {
    const std::string name = window->name();
    push(std::make_shared<WindowChain>(name, std::vector<WindowPtr>{std::move(window)}));
}

void Navigator::push(ChainPtr chain) {
    if (!chain || chain->size() == 0) return;
    if (std::find(stack_.begin(), stack_.end(), chain) != stack_.end()) {
        ESP_LOGW(TAG, "chain '%s' is already on the stack", chain->name().c_str());
        return;
    }
    Window* old = current();
    stack_.push_back(std::move(chain));
    show(old, old ? Transition::Push : Transition::None);
}

void Navigator::pop() {
    if (stack_.size() <= 1) return;
    Window* old = current();
    ChainPtr popped = stack_.back();
    stack_.pop_back();
    show(old, Transition::Pop);
    retire(std::move(popped));
}

void Navigator::pop_to(size_t depth) {
    depth = std::max<size_t>(depth, 1);
    if (stack_.size() <= depth) return;
    Window* old = current();
    std::vector<ChainPtr> popped;
    while (stack_.size() > depth) {
        popped.push_back(stack_.back());
        stack_.pop_back();
    }
    show(old, Transition::Pop);
    for (ChainPtr& c : popped) retire(std::move(c));
}

void Navigator::next() {
    WindowChain* c = current_chain();
    if (!c || !c->scrollable()) return;
    Window* old = current();
    c->step(+1);
    show(old, Transition::Next);
}

void Navigator::previous() {
    WindowChain* c = current_chain();
    if (!c || !c->scrollable()) return;
    Window* old = current();
    c->step(-1);
    show(old, Transition::Previous);
}

void Navigator::show(Window* old_window, Transition t) {
    Window* w = current();
    if (!w || w == old_window) return;

    if (old_window) old_window->on_deactivate();
    lv_obj_t* scr = w->screen();
    w->on_activate();

    lv_screen_load_anim_t anim = LV_SCREEN_LOAD_ANIM_NONE;
    switch (t) {
        case Transition::Next:     anim = LV_SCREEN_LOAD_ANIM_MOVE_LEFT; break;
        case Transition::Previous: anim = LV_SCREEN_LOAD_ANIM_MOVE_RIGHT; break;
        case Transition::Push:     anim = LV_SCREEN_LOAD_ANIM_OVER_BOTTOM; break;   // comes up from below (Jon)
        case Transition::Pop:      anim = LV_SCREEN_LOAD_ANIM_OUT_TOP; break;   // leaves the way the swipe went (up)
        case Transition::None:     break;
    }
    lv_screen_load_anim(scr, anim, anim == LV_SCREEN_LOAD_ANIM_NONE ? 0 : kAnimMs, 0, false);
    update_chrome();

    ESP_LOGI(TAG, "%s -> %s  [chain '%s' %u/%u, depth %u]", old_window ? old_window->name().c_str() : "-",
             w->name().c_str(), current_chain()->name().c_str(), unsigned(current_chain()->index() + 1),
             unsigned(current_chain()->size()), unsigned(stack_.size()));
}

void Navigator::retire(ChainPtr chain) {
    retired_.push_back(std::move(chain));
    if (retire_timer_) {
        lv_timer_reset(retire_timer_);
        return;
    }
    retire_timer_ = lv_timer_create(
        [](lv_timer_t* t) {
            auto* self = static_cast<Navigator*>(lv_timer_get_user_data(t));
            self->retire_timer_ = nullptr;  // repeat count 1: LVGL deletes the timer
            self->retired_.clear();
        },
        kRetireMs, this);
    lv_timer_set_repeat_count(retire_timer_, 1);
}

void Navigator::rebuild_all() {
    Window* w = current();
    for (Window* each : Window::all()) {
        if (each != w) each->discard_screen();
    }
    // Swap to a throwaway screen so the current one can be deleted.
    lv_obj_t* temp = lv_obj_create(nullptr);
    lv_screen_load(temp);
    if (w) w->discard_screen();
    // No screen uses the backdrops now: re-render them for the new theme.
    backdrop::clear();
    sprites::clear();
    if (w) {
        lv_screen_load(w->screen());
        w->on_activate();
    }
    lv_obj_delete(temp);
    lv_obj_clean(lv_layer_top());
    build_chrome();
    update_chrome();
}

// ---------------------------------------------------------------------------
// Chrome: edge hints and page dots on the top layer
// ---------------------------------------------------------------------------

void Navigator::build_chrome() {
    lv_obj_t* top = lv_layer_top();
    arc_left_ = make_edge_arc(top, kArcLeft);
    arc_right_ = make_edge_arc(top, kArcRight);
    arc_bottom_ = make_edge_arc(top, kArcBottom);
    chevron_left_ = make_chevron(top, LV_SYMBOL_LEFT, LV_ALIGN_LEFT_MID, 14, 0);
    chevron_right_ = make_chevron(top, LV_SYMBOL_RIGHT, LV_ALIGN_RIGHT_MID, -14, 0);
    chevron_bottom_ = make_chevron(top, LV_SYMBOL_UP, LV_ALIGN_BOTTOM_MID, 0, -12);

    hold_arc_ = lv_arc_create(top);
    lv_obj_set_size(hold_arc_, kSize - 8, kSize - 8);
    lv_obj_center(hold_arc_);
    lv_obj_remove_style(hold_arc_, nullptr, LV_PART_KNOB);
    lv_obj_set_clickable(hold_arc_, false);
    lv_obj_set_style_arc_opa(hold_arc_, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(hold_arc_, 12, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(hold_arc_, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(hold_arc_, palette().warning, LV_PART_INDICATOR);
    lv_obj_set_hidden(hold_arc_, true);
    hold_label_ = lv_label_create(top);
    lv_obj_set_style_text_color(hold_label_, palette().warning, 0);
    lv_obj_set_style_text_font(hold_label_, &lv_font_montserrat_28, 0);
    lv_obj_set_style_bg_color(hold_label_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(hold_label_, LV_OPA_70, 0);
    lv_obj_set_style_pad_hor(hold_label_, 14, 0);
    lv_obj_set_style_pad_ver(hold_label_, 6, 0);
    lv_obj_set_style_radius(hold_label_, 10, 0);
    lv_obj_align(hold_label_, LV_ALIGN_BOTTOM_MID, 0, -96);
    lv_obj_set_hidden(hold_label_, true);

    dots_ = lv_obj_create(top);
    lv_obj_remove_style_all(dots_);
    lv_obj_set_size(dots_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(dots_, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(dots_, 8, 0);
    lv_obj_set_clickable(dots_, false);
    lv_obj_align(dots_, LV_ALIGN_TOP_MID, 0, 16);
}

void Navigator::update_chrome() {
    WindowChain* c = current_chain();
    const bool sides = c && c->scrollable();
    const bool back = stack_.size() > 1;
    set_visible(arc_left_, sides);
    set_visible(arc_right_, sides);
    set_visible(chevron_left_, sides);
    set_visible(chevron_right_, sides);
    set_visible(arc_bottom_, back);
    set_visible(chevron_bottom_, back);

    lv_obj_clean(dots_);
    set_visible(dots_, sides);
    if (!sides) return;
    for (size_t i = 0; i < c->size(); ++i) {
        lv_obj_t* d = lv_obj_create(dots_);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 10, 10);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(d, i == c->index() ? palette().title : palette().button, 0);
        lv_obj_set_clickable(d, false);
    }
}

// ---------------------------------------------------------------------------
// Touch filter: screensaver wake + edge swipes
// ---------------------------------------------------------------------------

Navigator::Edge Navigator::edge_at(lv_point_t p) const {
    WindowChain* c = current_chain();
    const bool sides = c && c->scrollable();
    const bool back = stack_.size() > 1;
    if (sides && std::abs(p.y - kCenter) < kSideHalfSpan) {
        if (p.x < kSideZone) return Edge::Left;
        if (p.x >= kSize - kSideZone) return Edge::Right;
    }
    if (back && p.y >= kSize - kBottomZone && std::abs(p.x - kCenter) < kBottomHalfSpan) return Edge::Bottom;
    return Edge::None;
}

bool Navigator::filter_input(lv_indev_t* indev, bool pressed, lv_point_t p) {
    if (saver_active_) {
        if (pressed) {
            saver_wake();
            swallow_until_release_ = true;
        }
        return false;
    }
    if (swallow_until_release_) {
        if (!pressed) swallow_until_release_ = false;
        return false;
    }
    if (!pressed) {
        if (holding_) end_hold();  // let go too soon
        tracking_ = false;
        edge_ = Edge::None;
        owned_ = false;
        return false;
    }
    if (holding_) {
        update_hold(indev);
        return !owned_;
    }
    if (!tracking_) {
        tracking_ = true;
        start_ = p;
        edge_ = modal_ ? Edge::None : edge_at(p);
        Window* w = current();
        owned_ = edge_ != Edge::None && w && w->owns_edge_presses();
        return !owned_;
    }
    if (edge_ != Edge::None && pending_action_ == Edge::None) {
        const int32_t dx = p.x - start_.x;
        const int32_t dy = p.y - start_.y;
        bool fire = false;
        switch (edge_) {
            case Edge::Left:   fire = dx >= kTrigger && std::abs(dy) < dx; break;
            case Edge::Right:  fire = -dx >= kTrigger && std::abs(dy) < -dx; break;
            case Edge::Bottom: fire = -dy >= kTrigger && std::abs(dx) < -dy; break;
            case Edge::None:   break;
        }
        Window* w = current();
        if (fire && edge_ == Edge::Bottom && w && w->pop_hold_ms() > 0) {
            edge_ = Edge::None;
            begin_hold(indev, w->pop_hold_ms());
            if (hold_label_) lv_label_set_text(hold_label_, w->pop_hold_hint());
            return !owned_;
        }
        if (fire) {
            // Act after this indev read finishes, like the old URC's
            // micropython.schedule() trick, so the finger's release can't
            // land on a widget of the new window.
            pending_action_ = edge_;
            pending_indev_ = indev;
            edge_ = Edge::None;
            lv_async_call(&Navigator::run_edge_action, this);
        }
    }
    return !owned_;
}

void Navigator::run_edge_action(void* user) {
    auto* self = static_cast<Navigator*>(user);
    const Edge action = self->pending_action_;
    self->pending_action_ = Edge::None;
    if (self->pending_indev_) {
        lv_indev_reset(self->pending_indev_, nullptr);  // cancel the press (no click)
        lv_indev_wait_release(self->pending_indev_);
    }
    switch (action) {
        case Edge::Left:   self->previous(); break;
        case Edge::Right:  self->next(); break;
        case Edge::Bottom: self->pop(); break;
        case Edge::None:   break;
    }
}

void Navigator::begin_hold(lv_indev_t* indev, uint32_t ms) {
    holding_ = true;
    hold_start_ = lv_tick_get();
    hold_ms_ = ms;
    hold_indev_ = indev;
    // The press must not end as a click on the window, whether the hold
    // completes or not. (Not needed when the window never saw the press.)
    if (!owned_) lv_async_call(&Navigator::cancel_press, this);
    if (hold_arc_) {
        lv_arc_set_angles(hold_arc_, 90, 90);
        lv_obj_set_hidden(hold_arc_, false);
    }
    if (hold_label_) lv_obj_set_hidden(hold_label_, false);
}

void Navigator::update_hold(lv_indev_t* indev) {
    const uint32_t elapsed = lv_tick_elaps(hold_start_);
    if (elapsed >= hold_ms_) {
        end_hold();
        pending_action_ = Edge::Bottom;
        pending_indev_ = indev;
        lv_async_call(&Navigator::run_edge_action, this);
        return;
    }
    const int d = static_cast<int>(kHoldHalfSpan * elapsed / hold_ms_);
    if (hold_arc_) lv_arc_set_angles(hold_arc_, 90 - d, 90 + d);
}

void Navigator::end_hold() {
    holding_ = false;
    if (hold_arc_) lv_obj_set_hidden(hold_arc_, true);
    if (hold_label_) lv_obj_set_hidden(hold_label_, true);
}

void Navigator::cancel_press(void* user) {
    auto* self = static_cast<Navigator*>(user);
    if (self->hold_indev_) {
        lv_indev_reset(self->hold_indev_, nullptr);
        lv_indev_wait_release(self->hold_indev_);
    }
}

// ---------------------------------------------------------------------------
// Screensaver
// ---------------------------------------------------------------------------

void Navigator::set_screensaver_enabled(bool enabled) {
    saver_enabled_ = enabled;
    if (!enabled && saver_active_) saver_wake();
    if (enabled) lv_display_trigger_activity(lv_display_get_default());  // restart the countdown
}

void Navigator::saver_check() {
    if (!saver_enabled_ || saver_active_ || !backlight_) return;
    if (lv_display_get_inactive_time(lv_display_get_default()) >= saver_timeout_ms_) saver_activate();
}

void Navigator::saver_activate() {
    saved_brightness_ = backlight_->get();
    backlight_->set(0);
    saver_active_ = true;
    ESP_LOGI(TAG, "screensaver on");
    if (Window* w = current()) w->on_screensaver(true);
}

void Navigator::saver_wake() {
    backlight_->set(saved_brightness_ ? saved_brightness_ : 70);
    saver_active_ = false;
    lv_display_trigger_activity(lv_display_get_default());
    ESP_LOGI(TAG, "screensaver off");
    if (Window* w = current()) w->on_screensaver(false);
}

}  // namespace ui
