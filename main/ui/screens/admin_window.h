// Top-level window, from the old URC's AdminWindow: title, battery, and a
// tap on the title opens the robot chain.
#pragma once

#include "board/board.h"
#include "ui/nav/navigator.h"
#include "ui/nav/window.h"

namespace ui {

class AdminWindow : public Window {
public:
    AdminWindow(board::Board& b, ChainPtr robots);
    ~AdminWindow() override;

    void on_activate() override;
    void on_deactivate() override;
    void on_screensaver(bool active) override;

protected:
    void build(lv_obj_t* screen) override;

private:
    void update_battery();
    void stop_timer();

    board::Board& board_;
    ChainPtr robots_;
    lv_obj_t* battery_label_ = nullptr;
    lv_timer_t* timer_ = nullptr;
};

}  // namespace ui
