// Placeholder robot pages and their Choose menus, standing in for the old
// URC's per-robot root windows until the real ones are ported.
#pragma once

#include <string>
#include <vector>

#include "ui/nav/window.h"

namespace ui {

// A robot's root page in the robot chain. Tapping it opens its Choose menu
// (if it has menu items).
class RobotWindow : public Window {
public:
    RobotWindow(std::string name, lv_color_t accent, std::vector<std::string> menu);

protected:
    void build(lv_obj_t* screen) override;

private:
    lv_color_t accent_;
    std::vector<std::string> menu_;
};

// A pushed menu of choices (old: the "Choose" window).
class ChooseWindow : public Window {
public:
    ChooseWindow(std::string title, std::vector<std::string> items);

protected:
    void build(lv_obj_t* screen) override;

private:
    std::vector<std::string> items_;
};

}  // namespace ui
