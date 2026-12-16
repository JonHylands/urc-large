#include "ui/screens/robot_windows.h"

#include <memory>
#include <utility>

#include "esp_log.h"
#include "ui/nav/navigator.h"
#include "ui/theme.h"

namespace ui {

namespace {
constexpr const char* TAG = "robots";
constexpr int32_t kBadge = 260;
// Choose menu: sized to match the old URC's proportions at 2x resolution.
constexpr int32_t kMenuButtonW = 290;
constexpr int32_t kMenuButtonH = 66;
constexpr int32_t kMenuGap = 14;
}  // namespace

// ---------------------------------------------------------------------------
// RobotWindow
// ---------------------------------------------------------------------------

RobotWindow::RobotWindow(std::string name, const images::Jpeg* photo, lv_color_t accent,
                         std::vector<MenuItem> menu)
    : Window(std::move(name)), photo_(photo), accent_(accent), menu_(std::move(menu)) {}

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

    if (menu_.empty()) {
        lv_obj_set_clickable(target, false);
        return;
    }
    lv_obj_set_clickable(target, true);
    lv_obj_add_event_cb(
        target,
        [](lv_event_t* e) {
            auto* self = static_cast<RobotWindow*>(lv_event_get_user_data(e));
            nav().push(std::make_shared<ChooseWindow>(self->name(), self->menu_));
        },
        LV_EVENT_CLICKED, this);
}

lv_obj_t* RobotWindow::build_disc(lv_obj_t* scr) {
    // No photo: a tinted disc with the robot's name.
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
    lv_label_set_text(hint, menu_.empty() ? "no menu yet" : "tap for menu");
    lv_obj_align(hint, LV_ALIGN_CENTER, 0, kBadge / 2 + 28);
    return badge;
}

// ---------------------------------------------------------------------------
// ChooseWindow
// ---------------------------------------------------------------------------

ChooseWindow::ChooseWindow(std::string title, std::vector<MenuItem> items)
    : Window(std::move(title)), items_(std::move(items)) {}

void ChooseWindow::build(lv_obj_t* scr) {
    const auto& pal = palette();

    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, name().c_str());
    lv_obj_set_style_text_font(title, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(title, pal.title, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 46);

    lv_obj_t* column = lv_obj_create(scr);
    lv_obj_remove_style_all(column);
    lv_obj_set_size(column, kMenuButtonW, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(column, kMenuGap, 0);
    lv_obj_align(column, LV_ALIGN_CENTER, 0, 34);

    for (size_t i = 0; i < items_.size(); ++i) {
        const MenuItem& item = items_[i];
        lv_obj_t* btn = lv_button_create(column);
        lv_obj_set_size(btn, kMenuButtonW, kMenuButtonH);
        lv_obj_set_style_bg_color(btn, pal.button, 0);
        lv_obj_t* l = lv_label_create(btn);
        lv_label_set_text(l, item.label.c_str());
        lv_obj_set_style_text_font(l, &lv_font_montserrat_28, 0);
        lv_obj_center(l);
        lv_obj_set_user_data(btn, reinterpret_cast<void*>(i));
        lv_obj_add_event_cb(
            btn,
            [](lv_event_t* e) {
                auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
                auto* self = static_cast<ChooseWindow*>(lv_event_get_user_data(e));
                const MenuItem& item = self->items_[reinterpret_cast<size_t>(lv_obj_get_user_data(btn))];
                if (item.action) {
                    item.action();
                } else {
                    ESP_LOGI(TAG, "%s: %s not ported yet", self->name().c_str(), item.label.c_str());
                }
            },
            LV_EVENT_CLICKED, this);
    }
}

}  // namespace ui
