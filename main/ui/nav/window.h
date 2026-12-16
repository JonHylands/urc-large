// A Window is one full screen of UI: the C++ counterpart of the old URC's
// window.Window. It owns an LVGL screen object, built lazily on first show.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "lvgl.h"

namespace ui {

class Navigator;

class Window {
public:
    explicit Window(std::string name);
    virtual ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    const std::string& name() const { return name_; }

    // The LVGL screen, building it on first use.
    lv_obj_t* screen();
    // Drop the screen so the next screen() rebuilds it (e.g. after a theme
    // change). Must not be called on the window currently shown.
    void discard_screen();
    bool built() const { return screen_ != nullptr; }

    // Every Window currently alive, built or not (for theme rebuilds).
    static const std::vector<Window*>& all();

    // ---- Lifecycle, called by the Navigator (always in the LVGL task) ----
    // Just became the current window (old: activate).
    virtual void on_activate() {}
    // About to stop being the current window (old: about_to_close).
    virtual void on_deactivate() {}
    // Screensaver blanked (true) or restored (false) the display while this
    // window was current. Use it to pause/resume periodic work.
    virtual void on_screensaver(bool active) { (void)active; }

protected:
    // Create the window's widgets as children of `screen`. Called once per
    // build; the screen already has the theme background and no scrolling.
    virtual void build(lv_obj_t* screen) = 0;

    static Navigator& nav();

private:
    std::string name_;
    lv_obj_t* screen_ = nullptr;
};

using WindowPtr = std::shared_ptr<Window>;

}  // namespace ui
