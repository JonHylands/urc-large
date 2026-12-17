#include "ui/control_overlay.h"

#include <cstdint>
#include <string>

#include "esp_log.h"
#include "esp_timer.h"
#include "ui/draw.h"
#include "ui/info_overlay.h"
#include "ui/nav/navigator.h"
#include "ui/screens/roz_page.h"
#include "ui/theme.h"

namespace ui {

using namespace draw;

namespace {

const char* TAG = "control";

// A dimmed screen with a panel: title, text, and a row for buttons.
struct Panel {
    lv_obj_t* dim;
    lv_obj_t* body;
    lv_obj_t* row;
};

Panel make_panel(lv_obj_t* parent, const char* title, lv_color_t accent) {
    const Palette& pal = palette();
    lv_obj_t* dim = lv_obj_create(parent);
    lv_obj_remove_style_all(dim);
    lv_obj_set_size(dim, 480, 480);
    lv_obj_set_pos(dim, 0, 0);
    lv_obj_set_style_bg_color(dim, pal.background, 0);
    lv_obj_set_style_bg_opa(dim, LV_OPA_80, 0);
    lv_obj_set_clickable(dim, true);
    lv_obj_set_scrollable(dim, false);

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
    lv_obj_set_style_pad_row(panel, 14, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(panel, false);
    lv_obj_center(panel);

    lv_obj_t* head = make_label(panel, &lv_font_montserrat_28, tint(accent));
    lv_label_set_text(head, title);

    lv_obj_t* body = make_label(panel, &lv_font_montserrat_20, kText);
    lv_obj_set_width(body, lv_pct(100));
    lv_label_set_long_mode(body, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(body, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(body, 4, 0);

    lv_obj_t* row = lv_obj_create(panel);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 16, 0);
    lv_obj_set_scrollable(row, false);

    lv_obj_add_event_cb(dim, [](lv_event_t*) { Navigator::get().set_modal(false); }, LV_EVENT_DELETE, nullptr);
    Navigator::get().set_modal(true);
    return {dim, body, row};
}

lv_obj_t* add_button(lv_obj_t* row, const char* text, int32_t w, lv_event_cb_t cb, void* user,
                     lv_obj_t** label = nullptr) {
    lv_obj_t* b = rozpage::make_button(row, text, w, 44, 0, cb, user, label);
    lv_obj_set_align(b, LV_ALIGN_DEFAULT);
    return b;
}

// ---- asking for control ---------------------------------------------------

struct Gate {
    comms::Robot& robot;
    std::function<void()> action;
    Panel p{};
    lv_obj_t* ask = nullptr;
    lv_obj_t* ask_label = nullptr;
    lv_timer_t* timer = nullptr;
    uint32_t refusals = 0;
    bool asked = false;
    bool closing = false;

    void refresh() {
        if (closing) return;
        const std::string by = robot.controller_name().empty() ? "another URC" : robot.controller_name();
        if (robot.control() != comms::Robot::Control::Other) {
            // Control came: do what was tapped. (Unknown: the robot has gone quiet; just close.)
            if (asked && robot.control() == comms::Robot::Control::Mine) {
                auto run = new std::function<void()>(action);
                lv_async_call([](void* f) {
                    auto* fn = static_cast<std::function<void()>*>(f);
                    (*fn)();
                    delete fn;
                }, run);
            }
            closing = true;
            lv_obj_delete_async(p.dim);  // deletes this, through the dim's DELETE event
            return;
        }
        std::string text;
        bool can_ask = true;
        if (robot.control_refusals() != refusals) {
            text = by + " said no.";
            asked = false;
        } else if (asked || robot.control_asked()) {
            text = "Asking " + by + "...";
            can_ask = false;
        } else {
            text = by + " has control of " + robot.name() + ".";
        }
        lv_label_set_text(p.body, text.c_str());
        if (can_ask) lv_obj_remove_state(ask, LV_STATE_DISABLED);
        else lv_obj_add_state(ask, LV_STATE_DISABLED);
    }
};

void open_gate(comms::Robot& robot, lv_color_t accent, std::function<void()> action) {
    auto* g = new Gate{robot, std::move(action)};
    g->refusals = robot.control_refusals();
    g->p = make_panel(lv_screen_active(), robot.name().c_str(), accent);
    g->ask = add_button(g->p.row, "TAKE CONTROL", 186, [](lv_event_t* e) {
        auto* g = static_cast<Gate*>(lv_event_get_user_data(e));
        g->robot.request_control();
        g->refusals = g->robot.control_refusals();
        g->asked = true;
        g->refresh();
    }, g, &g->ask_label);
    add_button(g->p.row, "CLOSE", 106, [](lv_event_t* e) {
        auto* g = static_cast<Gate*>(lv_event_get_user_data(e));
        if (!g->closing) lv_obj_delete_async(g->p.dim);
        g->closing = true;
    }, g);
    g->timer = lv_timer_create([](lv_timer_t* t) { static_cast<Gate*>(lv_timer_get_user_data(t))->refresh(); }, 250, g);
    lv_obj_add_event_cb(g->p.dim, [](lv_event_t* e) {
        auto* g = static_cast<Gate*>(lv_event_get_user_data(e));
        lv_timer_delete(g->timer);
        delete g;
    }, LV_EVENT_DELETE, g);
    g->refresh();
}

std::string mission_text(comms::Robot& robot) {
    const std::string& m = robot.busy_mission();
    return robot.name() + " is running " + (m.empty() ? std::string("a mission") : m) + ".";
}

// ---- being asked ------------------------------------------------------------

constexpr int64_t kAnswerUs = 30'000'000;

struct Prompt {
    comms::Robot& robot;
    lv_color_t accent;
    uint32_t seen = 0;
    lv_obj_t* dim = nullptr;
    lv_obj_t* body = nullptr;
    int64_t opened_us = 0;

    void answer(bool allow) {
        ESP_LOGI(TAG, "%s control to %s", allow ? "handing" : "keeping", robot.requester_name().c_str());
        robot.answer_control(allow);
        if (dim) lv_obj_delete_async(dim);
        dim = nullptr;
    }

    void poll() {
        if (robot.control_requests() != seen) {
            seen = robot.control_requests();
            if (!dim) {
                Panel p = make_panel(lv_layer_top(), "CONTROL", accent);
                dim = p.dim;
                body = p.body;
                add_button(p.row, "ALLOW", 140, [](lv_event_t* e) { static_cast<Prompt*>(lv_event_get_user_data(e))->answer(true); }, this);
                add_button(p.row, "NO", 140, [](lv_event_t* e) { static_cast<Prompt*>(lv_event_get_user_data(e))->answer(false); }, this);
                lv_obj_add_event_cb(dim, [](lv_event_t* e) {
                    auto* pr = static_cast<Prompt*>(lv_event_get_user_data(e));
                    if (pr->dim == lv_event_get_current_target_obj(e)) pr->dim = nullptr;
                }, LV_EVENT_DELETE, this);
            }
            opened_us = esp_timer_get_time();
            const std::string text = robot.requester_name() + " wants to control " + robot.name() + ".";
            lv_label_set_text(body, text.c_str());
        }
        if (dim && esp_timer_get_time() - opened_us > kAnswerUs) answer(false);
    }
};

}  // namespace

std::function<void()> control_gate(comms::Robot& robot, lv_color_t accent, std::function<void()> action) {
    return [&robot, accent, action] {
        if (robot.control() == comms::Robot::Control::Other) {
            open_gate(robot, accent, action);
        } else if (robot.in_mission()) {
            show_info(lv_screen_active(), "MISSION RUNNING", mission_text(robot) + " End it first.", accent);
        } else {
            action();
        }
    };
}

void watch_control_requests(comms::Robot& robot, lv_color_t accent) {
    auto* pr = new Prompt{robot, accent};  // lives as long as the URC runs
    pr->seen = robot.control_requests();
    lv_timer_create([](lv_timer_t* t) { static_cast<Prompt*>(lv_timer_get_user_data(t))->poll(); }, 250, pr);
}

bool leave_if_not_ours(comms::Robot& robot, size_t depth, lv_color_t accent) {
    std::string why;
    if (robot.control() == comms::Robot::Control::Other) {
        why = (robot.controller_name().empty() ? std::string("Another URC") : robot.controller_name()) +
              " has control of " + robot.name() + " now.";
    } else if (robot.in_mission()) {
        why = mission_text(robot);
    } else {
        return false;
    }
    ESP_LOGI(TAG, "leaving %s's screens: %s", robot.name().c_str(), why.c_str());
    struct Leave {
        size_t depth;
        std::string title, text;
        lv_color_t accent;
    };
    auto* l = new Leave{depth, robot.name(), why, accent};
    lv_async_call([](void* p) {
        auto* l = static_cast<Leave*>(p);
        Navigator& nav = Navigator::get();
        if (nav.depth() > l->depth) {
            nav.pop_to(l->depth);
            if (Window* w = nav.current()) show_info(w->screen(), l->title, l->text, l->accent);
        }
        delete l;
    }, l);
    return true;
}

}  // namespace ui
