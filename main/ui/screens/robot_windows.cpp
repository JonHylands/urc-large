#include "ui/screens/robot_windows.h"

#include <memory>
#include <utility>

#include "ui/nav/navigator.h"
#include "ui/backdrop.h"
#include "ui/theme.h"

namespace ui {

namespace {
constexpr int32_t kBadge = 260;
}  // namespace

// ---------------------------------------------------------------------------
// RobotWindow
// ---------------------------------------------------------------------------

RobotWindow::RobotWindow(std::string name, const images::Jpeg* photo, lv_color_t accent,
                         std::vector<MenuItem> menu, std::function<void()> on_open)
    : Window(std::move(name)), photo_(photo), accent_(accent), on_open_(std::move(on_open)) {
    if (!menu.empty()) menu_ = make_card_chain(this->name() + " menu", this->name(), accent_, menu);
}

void RobotWindow::build(lv_obj_t* scr) {
    const lv_image_dsc_t* img = photo_ ? images::get(*photo_) : nullptr;
    lv_obj_t* target;
    if (img) {
        target = lv_image_create(scr);
        lv_image_set_src(target, img);
        lv_obj_center(target);
        // Darken while pressed, as tap feedback.
        lv_obj_set_style_image_recolor(target, lv_color_black(), LV_STATE_PRESSED);
        lv_obj_set_style_image_recolor_opa(target, LV_OPA_40, LV_STATE_PRESSED);

        // Name tag, low on the photo, clear of the bottom swipe zone hint.
        lv_obj_t* tag = lv_label_create(scr);
        lv_label_set_text(tag, name().c_str());
        lv_obj_set_style_text_font(tag, &lv_font_montserrat_28, 0);
        lv_obj_set_style_text_color(tag, palette().title, 0);
        lv_obj_set_style_bg_color(tag, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(tag, LV_OPA_60, 0);
        lv_obj_set_style_radius(tag, 18, 0);
        lv_obj_set_style_pad_hor(tag, 18, 0);
        lv_obj_set_style_pad_ver(tag, 6, 0);
        lv_obj_align(tag, LV_ALIGN_BOTTOM_MID, 0, -64);
        lv_obj_set_clickable(tag, false);
    } else {
        target = build_disc(scr);
    }

    if (!menu_) {
        lv_obj_set_clickable(target, false);
        return;
    }
    lv_obj_set_clickable(target, true);
    lv_obj_add_event_cb(
        target,
        [](lv_event_t* e) {
            auto* self = static_cast<RobotWindow*>(lv_event_get_user_data(e));
            if (self->on_open_) self->on_open_();
            nav().push(self->menu_);
        },
        LV_EVENT_CLICKED, this);
}

lv_obj_t* RobotWindow::build_disc(lv_obj_t* scr) {
    // No photo: a tinted disc with the robot's name, on the backdrop.
    backdrop::apply(scr, accent_);
    lv_obj_t* badge = lv_obj_create(scr);
    lv_obj_remove_style_all(badge);
    lv_obj_set_size(badge, kBadge, kBadge);
    lv_obj_center(badge);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(badge, accent_, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_30, 0);
    lv_obj_set_style_border_color(badge, accent_, 0);
    lv_obj_set_style_border_width(badge, 4, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_60, LV_STATE_PRESSED);

    lv_obj_t* name = lv_label_create(badge);
    lv_label_set_text(name, this->name().c_str());
    lv_obj_set_style_text_font(name, &lv_font_montserrat_40, 0);
    lv_obj_set_style_text_color(name, palette().title, 0);
    lv_obj_center(name);

    lv_obj_t* hint = lv_label_create(scr);
    lv_label_set_text(hint, menu_ ? "tap for menu" : "no menu yet");
    lv_obj_align(hint, LV_ALIGN_CENTER, 0, kBadge / 2 + 28);
    return badge;
}

}  // namespace ui
