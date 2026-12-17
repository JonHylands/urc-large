// A robot's page in the robot chain, and its menu: a chain of cards
// (ui/screens/card_window.h).
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/images.h"
#include "ui/nav/navigator.h"
#include "ui/nav/window.h"
#include "ui/screens/card_window.h"

namespace ui {

// A robot's root page in the robot chain: its photo, full screen, as on the
// old URC. Tapping it opens its menu cards (if it has menu items); the chain
// is kept, so it reopens on the card last used.
class RobotWindow : public Window {
public:
    // photo may be null: falls back to a tinted disc in the accent colour.
    // `on_open` runs each time the menu is opened (e.g. to ask the robot for
    // its missions).
    RobotWindow(std::string name, const images::Jpeg* photo, lv_color_t accent, std::vector<MenuItem> menu,
                std::function<void()> on_open = nullptr);

protected:
    void build(lv_obj_t* screen) override;

private:
    lv_obj_t* build_disc(lv_obj_t* screen);
    const images::Jpeg* photo_;
    lv_color_t accent_;
    ChainPtr menu_;
    std::function<void()> on_open_;
};

}  // namespace ui
