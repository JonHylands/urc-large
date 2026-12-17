// Mission picker and run screen, from the old URC's Roz/Pendu windows.
//
//   MissionWindow  one per mission in a category's chain: a card with the
//                  mission's name (tap it for the description), a round RUN
//                  button and the link status. RUN opens the run screen the
//                  mission names (ui/screens/run_screens.h).
//   RunWindow      live telemetry while a mission runs. Opens PAUSED (as
//                  before); tap the middle to toggle pause. Sends
//                  MISSION-STARTED on open, MISSION-STATUS on each toggle,
//                  MISSION-ENDED on close, and holds off the screensaver.
#pragma once

#include <functional>
#include <string>

#include "board/board.h"
#include "comms/link.h"
#include "ui/nav/window.h"

namespace ui {

class MissionWindow : public Window {
public:
    // `category` is the mission's category (sent with MISSION-STARTED);
    // `default_screen` the run screen when the mission names none.
    MissionWindow(board::Board& b, comms::Robot& robot, comms::Mission mission, std::string category,
                  lv_color_t accent, std::string default_screen);
    ~MissionWindow() override;

    void on_activate() override;
    void on_deactivate() override;
    void on_screensaver(bool active) override;

protected:
    void build(lv_obj_t* screen) override;

private:
    void refresh();
    void stop_timer();

    board::Board& board_;
    comms::Robot& robot_;
    comms::Mission mission_;
    std::string category_;
    lv_color_t accent_;
    std::string default_screen_;
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* info_ = nullptr;  // the open description overlay, if any
    lv_timer_t* timer_ = nullptr;
};

// How a RunWindow behaves (the generic run screen and the sample one).
struct RunOptions {
    std::string category;  // sent with MISSION-STARTED
    bool sends = true;     // false: a demo; nothing is sent to the robot
    std::string hint;      // shown under the clock, e.g. an unknown screen id
};

class RunWindow : public Window {
public:
    RunWindow(board::Board& b, comms::Robot& robot, std::string mission, lv_color_t accent, RunOptions options = {});
    ~RunWindow() override;

    void on_activate() override;
    void on_deactivate() override;

protected:
    void build(lv_obj_t* screen) override;

private:
    void toggle_pause();
    void refresh();
    void stop_timer();
    int64_t elapsed_ms() const;

    board::Board& board_;
    comms::Robot& robot_;
    lv_color_t accent_;
    RunOptions options_;
    bool paused_ = true;
    int64_t run_ms_ = 0;            // accumulated while running
    int64_t running_since_us_ = 0;  // 0 while paused
    lv_timer_t* timer_ = nullptr;
    uint32_t refresh_count_ = 0;
    float urc_volts_ = 0;

    lv_obj_t* status_ = nullptr;
    lv_obj_t* clock_ = nullptr;
    lv_obj_t* details_ = nullptr;
    lv_obj_t* link_ = nullptr;
    lv_obj_t* volts_ = nullptr;
};

}  // namespace ui
