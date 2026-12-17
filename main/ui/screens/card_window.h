// Menu cards: each menu entry is a full-screen card in a window chain
// (swipe left and right, tap anywhere to open), in place of a column of
// buttons. A card has
//
//   - a caption at the top (the robot's name),
//   - a dial in the middle: a ticked ring with a preview drawn inside, such
//     as a route for MISSION or range cones for SENSORS,
//   - the entry's label, and a status line under it, refreshed every second,
//
// on the accent-tinted backdrop (ui/backdrop.h). See ui/screens/card_previews.h
// for the previews and status lines.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "lvgl.h"
#include "ui/draw.h"
#include "ui/nav/navigator.h"
#include "ui/nav/window.h"

namespace ui {

struct CardStatus {
    std::string text;
    lv_color_t color;
};

// Draws inside the dial, centred on `c` (radius about 110 px). `version`, if
// given, returns something that changes whenever the drawing might (a live
// preview: the robot's packet count); the card redraws its dial only then. A
// preview without one is drawn once.
struct CardPreview {
    using Draw = std::function<void(const draw::Painter& p, lv_point_t c, lv_color_t accent)>;
    Draw draw;
    std::function<uint32_t()> version;

    CardPreview() = default;
    template <typename F>
    CardPreview(F f, std::function<uint32_t()> v = nullptr) : draw(std::move(f)), version(std::move(v)) {}
    explicit operator bool() const { return bool(draw); }
    void operator()(const draw::Painter& p, lv_point_t c, lv_color_t accent) const { draw(p, c, accent); }
};
using CardStatusFn = std::function<CardStatus(lv_color_t accent)>;

// One entry in a robot's menu.
struct MenuItem {
    std::string label;
    std::function<void()> action;  // null: not ported yet (logged when tapped)
    CardPreview preview;           // null: an empty dial
    CardStatusFn status;           // null: no status line
    std::string info;              // non-empty: tapping the label shows it (ui/info_overlay.h)
};

class CardWindow : public Window {
public:
    CardWindow(std::string caption, lv_color_t accent, MenuItem item);
    ~CardWindow() override;

    void on_activate() override;
    void on_deactivate() override;
    void on_screensaver(bool active) override;
    // The whole card is the button, so a swipe must never also tap it.
    bool owns_edge_presses() const override { return true; }

protected:
    void build(lv_obj_t* screen) override;

private:
    void refresh();
    void stop_timer();
    void draw(lv_event_t* e);

    std::string caption_;
    lv_color_t accent_;
    MenuItem item_;
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* info_ = nullptr;  // the open description overlay, if any
    lv_timer_t* timer_ = nullptr;
    uint32_t preview_version_ = 0;
};

// A chain of cards, one per item, all captioned `caption`.
ChainPtr make_card_chain(const std::string& name, const std::string& caption, lv_color_t accent,
                         const std::vector<MenuItem>& items);

// The dial's tick ring (also used around the mission card's RUN button).
void draw_tick_ring(const draw::Painter& p, lv_point_t c, int32_t r, lv_color_t edge);

}  // namespace ui
