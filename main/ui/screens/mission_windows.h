// Mission picker and run screen, from the old URC's Roz/Pendu windows.
//
//   MissionWindow  one per mission in a robot's mission chain: a card with
//                  the mission's name, a round RUN button and the link status.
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
    // What RUN opens. Default: the generic RunWindow.
    using RunAction = std::function<void(board::Board&, comms::Robot&, const std::string& mission)>;
    MissionWindow(board::Board& b, comms::Robot& robot, std::string mission, lv_color_t accent,
                  RunAction run = nullptr);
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
    lv_color_t accent_;
    RunAction run_;
    lv_obj_t* status_ = nullptr;
    lv_timer_t* timer_ = nullptr;
};

class RunWindow : public Window {
public:
    RunWindow(board::Board& b, comms::Robot& robot, std::string mission, lv_color_t accent);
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
