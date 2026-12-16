#include "ui/screens/theme_window.h"

#include <cstdint>
#include <string>

#include "ui/nav/navigator.h"
#include "ui/backdrop.h"
#include "ui/theme.h"

namespace ui {

namespace {
constexpr int32_t kButtonW = 290;
constexpr int32_t kButtonH = 66;
constexpr int32_t kGap = 14;
// Room for about three themes; more scroll.
constexpr int32_t kListMaxH = 3 * kButtonH + 2 * kGap + 20;

// Runs after the click event has finished: rebuilding deletes this window's
// own screen, which can't happen inside one of its event callbacks.
void apply_theme_async(void* index) {
    set_theme(reinterpret_cast<uintptr_t>(index));
    Navigator::get().rebuild_all();
}
}  // namespace

ThemeWindow::ThemeWindow() : Window("THEMES") {}

void ThemeWindow::build(lv_obj_t* scr) {
    backdrop::apply(scr, palette().scroll);

    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, "THEMES");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(title, palette().title, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 46);

    lv_obj_t* column = lv_obj_create(scr);
    lv_obj_remove_style_all(column);
    lv_obj_set_size(column, kButtonW, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(column, kGap, 0);
    lv_obj_set_style_max_height(column, kListMaxH, 0);
    lv_obj_set_scroll_dir(column, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(column, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_align(column, LV_ALIGN_CENTER, 0, 34);

    const Theme& current = current_theme();
    for (size_t i = 0; i < theme_count(); ++i) {
        const Theme& t = theme(i);
        const bool selected = &t == &current;

        // Preview: the button wears the theme it stands for.
        lv_obj_t* btn = lv_button_create(column);
        lv_obj_set_size(btn, kButtonW, kButtonH);
        lv_obj_set_style_bg_color(btn, t.palette.background, 0);
        lv_obj_set_style_border_color(btn, t.palette.title, 0);
        lv_obj_set_style_border_width(btn, selected ? 4 : 2, 0);
        lv_obj_set_style_shadow_width(btn, 0, 0);
        lv_obj_set_style_bg_color(btn, t.palette.button, LV_STATE_PRESSED);

        lv_obj_t* l = lv_label_create(btn);
        const std::string text = selected ? std::string(LV_SYMBOL_OK " ") + t.label : t.label;
        lv_label_set_text(l, text.c_str());
        lv_obj_set_style_text_font(l, &lv_font_montserrat_28, 0);
        lv_obj_set_style_text_color(l, t.palette.title, 0);
        lv_obj_center(l);

        lv_obj_add_event_cb(
            btn,
            [](lv_event_t* e) { lv_async_call(apply_theme_async, lv_event_get_user_data(e)); },
            LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
    }
}

}  // namespace ui
