// Theme picker (old URC: ThemeWindow in the admin chain). Lists every
// theme-*.json found in storage (see ui/theme.h). Each button is drawn in its
// own theme's colours; tapping one applies and saves it.
#pragma once

#include "ui/nav/window.h"

namespace ui {

class ThemeWindow : public Window {
public:
    ThemeWindow();

protected:
    void build(lv_obj_t* screen) override;
};

}  // namespace ui
