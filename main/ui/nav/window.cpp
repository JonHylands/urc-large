#include "ui/nav/window.h"

#include <algorithm>
#include <utility>

#include "ui/nav/navigator.h"
#include "ui/theme.h"

namespace ui {

namespace {
std::vector<Window*>& registry() {
    static std::vector<Window*> windows;
    return windows;
}
}  // namespace

Window::Window(std::string name) : name_(std::move(name)) { registry().push_back(this); }

Window::~Window() {
    discard_screen();
    auto& r = registry();
    r.erase(std::remove(r.begin(), r.end(), this), r.end());
}

const std::vector<Window*>& Window::all() { return registry(); }

lv_obj_t* Window::screen() {
    if (!screen_) {
        screen_ = lv_obj_create(nullptr);
        lv_obj_set_style_bg_color(screen_, palette().background, 0);
        lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(screen_, palette().label, 0);
        lv_obj_set_scrollable(screen_, false);
        build(screen_);
    }
    return screen_;
}

void Window::discard_screen() {
    if (screen_) {
        lv_obj_delete(screen_);
        screen_ = nullptr;
    }
}

Navigator& Window::nav() { return Navigator::get(); }

}  // namespace ui
