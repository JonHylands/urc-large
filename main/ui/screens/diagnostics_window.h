// Hardware check window (formerly the bring-up screen): panel alignment,
// colour order, touch mapping, backlight, buzzer, battery and heap.
#pragma once

#include "board/board.h"
#include "ui/nav/window.h"

namespace ui {

class DiagnosticsWindow : public Window {
public:
    explicit DiagnosticsWindow(board::Board& b);
    ~DiagnosticsWindow() override;

    void on_activate() override;
    void on_deactivate() override;
    void on_screensaver(bool active) override;

protected:
    void build(lv_obj_t* screen) override;

private:
    static void on_screen_touch(lv_event_t* e);
    static void on_brightness(lv_event_t* e);
    static void on_beep(lv_event_t* e);
    void update_status();
    void stop_timers();

    board::Board& board_;
    lv_obj_t* touch_label_ = nullptr;
    lv_obj_t* status_label_ = nullptr;
    lv_obj_t* dot_ = nullptr;
    lv_obj_t* slider_ = nullptr;
    lv_obj_t* bl_label_ = nullptr;
    lv_timer_t* status_timer_ = nullptr;
    lv_timer_t* buzz_off_ = nullptr;
};

}  // namespace ui
