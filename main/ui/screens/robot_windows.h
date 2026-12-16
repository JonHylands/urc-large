// Placeholder robot pages and their Choose menus, standing in for the old
// URC's per-robot root windows until the real ones are ported.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/images.h"
#include "ui/nav/window.h"

namespace ui {

// One entry in a Choose menu. A null action means "not ported yet" (logged).
struct MenuItem {
    std::string label;
    std::function<void()> action;
};

// A robot's root page in the robot chain: its photo, full screen, as on the
// old URC. Tapping it opens its Choose menu (if it has menu items).
class RobotWindow : public Window {
public:
    // photo may be null: falls back to a tinted disc in the accent colour.
    RobotWindow(std::string name, const images::Jpeg* photo, lv_color_t accent, std::vector<MenuItem> menu);

protected:
    void build(lv_obj_t* screen) override;

private:
    lv_obj_t* build_disc(lv_obj_t* screen);
    const images::Jpeg* photo_;
    lv_color_t accent_;
    std::vector<MenuItem> menu_;
};

// A pushed menu of choices (old: the "Choose" window).
class ChooseWindow : public Window {
public:
    ChooseWindow(std::string title, std::vector<MenuItem> items);

protected:
    void build(lv_obj_t* screen) override;

private:
    std::vector<MenuItem> items_;
};

}  // namespace ui
