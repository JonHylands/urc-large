// Navigation model ported from the MicroPython URC's WindowManager:
//
//  * A WindowChain is a ring of windows. Swipe in from the right edge for
//    the next one, from the left edge for the previous one (wraps around).
//  * The Navigator holds a stack of chains, one per level. push() adds a
//    level (a single window is a 1-window chain); swiping up from the bottom
//    edge pops back to the level below. A window can ask for the swipe to be
//    held first (Window::pop_hold_ms): a ring fills along the bottom edge,
//    and letting go early cancels.
//  * Screensaver: after a period with no touches the backlight goes off. The
//    touch that wakes it is swallowed so it can't press anything.
//
// Edge hints (arcs and chevrons on the bezel) and page dots are drawn on
// LVGL's top layer and updated on every change.
//
// Everything here must run in the LVGL task or under gfx::Lock.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "board/backlight.h"
#include "lvgl.h"
#include "ui/nav/window.h"

namespace ui {

class WindowChain {
public:
    WindowChain(std::string name, std::vector<WindowPtr> windows, size_t start = 0);

    const std::string& name() const { return name_; }
    Window& current() const { return *windows_[index_]; }
    size_t index() const { return index_; }
    size_t size() const { return windows_.size(); }
    bool scrollable() const { return windows_.size() > 1; }
    const std::vector<WindowPtr>& windows() const { return windows_; }

    void step(int delta);  // +1 next, -1 previous, wrapping
    // Make `w` current if it belongs to this chain.
    bool select(const Window& w);

private:
    std::string name_;
    std::vector<WindowPtr> windows_;
    size_t index_ = 0;
};

using ChainPtr = std::shared_ptr<WindowChain>;

class Navigator {
public:
    static Navigator& get();

    // Install the touch filter, edge hints and screensaver timer. Once, after
    // gfx::start(). The backlight is switched by the screensaver.
    void init(board::Backlight& backlight);

    // ---- Stack ----
    void push(WindowPtr window);   // as a 1-window chain
    void push(ChainPtr chain);     // a chain can be pushed again later; it keeps its position
    void pop();                    // no-op on the bottom level
    void pop_to(size_t depth);     // pop levels until `depth` are left, in one transition
    void next();
    void previous();

    Window* current() const;
    WindowChain* current_chain() const;
    size_t depth() const { return stack_.size(); }

    // Discard every built screen and rebuild the visible one (theme change).
    void rebuild_all();

    // While modal (an overlay is open), edge swipes do nothing: presses all
    // go to the window.
    void set_modal(bool modal) { modal_ = modal; }
    bool modal() const { return modal_; }

    // ---- Screensaver ----
    void set_screensaver_enabled(bool enabled);  // run screens turn it off
    bool screensaver_enabled() const { return saver_enabled_; }
    void set_screensaver_timeout(uint32_t ms) { saver_timeout_ms_ = ms; }
    bool screensaver_active() const { return saver_active_; }

private:
    enum class Transition { None, Next, Previous, Push, Pop };
    enum class Edge { None, Left, Right, Bottom };

    Navigator() = default;

    void show(Window* old_window, Transition t);
    void update_chrome();
    void build_chrome();
    void retire(ChainPtr chain);

    bool filter_input(lv_indev_t* indev, bool pressed, lv_point_t p);
    Edge edge_at(lv_point_t p) const;
    static void run_edge_action(void* user);
    void begin_hold(lv_indev_t* indev, uint32_t ms);
    void update_hold(lv_indev_t* indev);
    void end_hold();
    static void cancel_press(void* user);

    void saver_check();
    void saver_activate();
    void saver_wake();

    std::vector<ChainPtr> stack_;
    // Chains popped while their screen may still be animating out.
    std::vector<ChainPtr> retired_;
    lv_timer_t* retire_timer_ = nullptr;

    // Edge-swipe tracking
    bool tracking_ = false;
    Edge edge_ = Edge::None;
    lv_point_t start_ = {0, 0};
    Edge pending_action_ = Edge::None;
    lv_indev_t* pending_indev_ = nullptr;
    bool swallow_until_release_ = false;
    bool owned_ = false;
    bool modal_ = false;  // this press started in an edge zone of a window that owns those

    // Hold-to-pop
    bool holding_ = false;
    uint32_t hold_start_ = 0;
    uint32_t hold_ms_ = 0;
    lv_indev_t* hold_indev_ = nullptr;
    lv_obj_t* hold_arc_ = nullptr;
    lv_obj_t* hold_label_ = nullptr;

    // Chrome
    lv_obj_t* arc_left_ = nullptr;
    lv_obj_t* arc_right_ = nullptr;
    lv_obj_t* arc_bottom_ = nullptr;
    lv_obj_t* chevron_left_ = nullptr;
    lv_obj_t* chevron_right_ = nullptr;
    lv_obj_t* chevron_bottom_ = nullptr;
    lv_obj_t* dots_ = nullptr;

    // Screensaver
    board::Backlight* backlight_ = nullptr;
    bool saver_enabled_ = true;
    bool saver_active_ = false;
    uint32_t saver_timeout_ms_ = 60'000;
    uint8_t saved_brightness_ = 0;
};

}  // namespace ui
