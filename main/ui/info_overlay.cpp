#include "ui/info_overlay.h"

#include "ui/draw.h"
#include "ui/nav/navigator.h"
#include "ui/theme.h"

namespace ui {

using namespace draw;

lv_obj_t* show_info(lv_obj_t* screen, const std::string& title, const std::string& text, lv_color_t accent) {
    const Palette& pal = palette();
    lv_obj_t* dim = lv_obj_create(screen);
    lv_obj_remove_style_all(dim);
    lv_obj_set_size(dim, 480, 480);
    lv_obj_set_pos(dim, 0, 0);
    lv_obj_set_style_bg_color(dim, pal.background, 0);
    lv_obj_set_style_bg_opa(dim, LV_OPA_80, 0);
    lv_obj_set_clickable(dim, true);  // and so taps don't reach the window underneath

    lv_obj_t* panel = lv_obj_create(dim);
    lv_obj_remove_style_all(panel);
    lv_obj_set_width(panel, 364);
    lv_obj_set_height(panel, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(panel, 32, 0);
    lv_obj_set_style_bg_color(panel, mix(kConeBg, accent, 0.14f), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(panel, accent, 0);
    lv_obj_set_style_border_width(panel, 3, 0);
    lv_obj_set_style_pad_hor(panel, 26, 0);
    lv_obj_set_style_pad_ver(panel, 22, 0);
    lv_obj_set_style_pad_row(panel, 12, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(panel, false);
    lv_obj_set_scrollable(panel, false);

    lv_obj_t* head = make_label(panel, &lv_font_montserrat_28, tint(accent));
    lv_obj_set_width(head, lv_pct(100));
    lv_label_set_long_mode(head, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(head, title.c_str());

    lv_obj_t* body = make_label(panel, &lv_font_montserrat_20, kText);
    lv_obj_set_width(body, lv_pct(100));
    lv_label_set_long_mode(body, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_line_space(body, 4, 0);
    lv_label_set_text(body, text.c_str());

    lv_obj_t* hint = make_label(panel, &lv_font_montserrat_14, kDim);
    lv_obj_set_style_text_letter_space(hint, 3, 0);
    lv_label_set_text(hint, "TAP TO CLOSE");

    // Fit the round screen: a long text gets the panel's full height, and
    // whatever doesn't fit is cut (it's meant to be a sentence or two).
    lv_obj_set_style_max_height(panel, 400, 0);
    lv_obj_center(panel);

    lv_obj_add_event_cb(dim, [](lv_event_t* e) { lv_obj_delete_async(lv_event_get_current_target_obj(e)); },
                        LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(dim, [](lv_event_t*) { Navigator::get().set_modal(false); }, LV_EVENT_DELETE, nullptr);
    Navigator::get().set_modal(true);
    return dim;
}

lv_obj_t* make_info_glyph(lv_obj_t* parent, lv_point_t c, lv_color_t color) {
    constexpr int32_t kD = 24;
    lv_obj_t* ring = lv_obj_create(parent);
    lv_obj_remove_style_all(ring);
    lv_obj_set_size(ring, kD, kD);
    lv_obj_set_pos(ring, c.x - kD / 2, c.y - kD / 2);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, color, 0);
    lv_obj_set_clickable(ring, false);
    lv_obj_t* i = make_label(ring, &lv_font_montserrat_14, color);
    lv_label_set_text(i, "i");
    lv_obj_center(i);
    return ring;
}

}  // namespace ui
