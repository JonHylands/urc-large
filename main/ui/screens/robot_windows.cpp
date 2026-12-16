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
constexpr int32_t kMenuButtonW = 240;
constexpr int32_t kMenuButtonH = 56;
constexpr int32_t kMenuGap = 12;
}  // namespace

// ---------------------------------------------------------------------------
// RobotWindow
// ---------------------------------------------------------------------------

RobotWindow::RobotWindow(std::string name, lv_color_t accent, std::vector<std::string> menu)
    : Window(std::move(name)), accent_(accent), menu_(std::move(menu)) {}

void RobotWindow::build(lv_obj_t* scr) {
    // Stand-in for the robot's photo: a tinted disc with its name.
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

    if (menu_.empty()) {
        lv_obj_set_clickable(badge, false);
        return;
    }
    lv_obj_set_clickable(badge, true);
    lv_obj_add_event_cb(
        badge,
        [](lv_event_t* e) {
            auto* self = static_cast<RobotWindow*>(lv_event_get_user_data(e));
            nav().push(std::make_shared<ChooseWindow>(self->name(), self->menu_));
        },
        LV_EVENT_CLICKED, this);
}

// ---------------------------------------------------------------------------
// ChooseWindow
// ---------------------------------------------------------------------------

ChooseWindow::ChooseWindow(std::string title, std::vector<std::string> items)
    : Window(std::move(title)), items_(std::move(items)) {}

void ChooseWindow::build(lv_obj_t* scr) {
    const auto& pal = palette();

    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, name().c_str());
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(title, pal.title, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 64);

    lv_obj_t* column = lv_obj_create(scr);
    lv_obj_remove_style_all(column);
    lv_obj_set_size(column, kMenuButtonW, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(column, kMenuGap, 0);
    lv_obj_align(column, LV_ALIGN_CENTER, 0, 20);

    for (const auto& item : items_) {
        lv_obj_t* btn = lv_button_create(column);
        lv_obj_set_size(btn, kMenuButtonW, kMenuButtonH);
        lv_obj_set_style_bg_color(btn, pal.button, 0);
        lv_obj_t* l = lv_label_create(btn);
        lv_label_set_text(l, item.c_str());
        lv_obj_center(l);
        lv_obj_add_event_cb(
            btn,
            [](lv_event_t* e) {
                auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
                auto* self = static_cast<ChooseWindow*>(lv_event_get_user_data(e));
                const char* item = lv_label_get_text(lv_obj_get_child(btn, 0));
                ESP_LOGI(TAG, "%s: chose %s (not ported yet)", self->name().c_str(), item);
            },
            LV_EVENT_CLICKED, this);
    }
}

}  // namespace ui
