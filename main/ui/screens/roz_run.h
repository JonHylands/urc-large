// Roz's run screen: three pages in a chain, swiped left/right while a
// mission runs (design: the "URC-LARGE Roz screens" canvas).
//
//   radar  top-down Roz, its five range cones, a heading ring with the target
//   map    the walked trail, cones reached, the target, walking stats
//   body   pitch/roll horizon, servo bus, hottest servo, power, loop time
//
// One RunSession is shared by the pages. It sends MISSION-STARTED when it is
// made (RUN pressed) and MISSION-ENDED when the last page lets go of it
// (the chain popped, by a swipe up from the bottom held for a second).
// Every page: tap anywhere to pause or resume; paused shows an overlay.
//
// Roz's frame (python/roz): pos and t_pos in mm, heading in degrees with 0
// along +x and increasing toward +y. The map draws +y downward, so a yaw
// that increases clockwise (as the IMU's does) draws the right way round.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "board/board.h"
#include "comms/link.h"
#include "ui/nav/navigator.h"

namespace ui {

class RunSession {
public:
    RunSession(board::Board& b, comms::Robot& robot, std::string mission, std::string category = "");
    ~RunSession();
    RunSession(const RunSession&) = delete;
    RunSession& operator=(const RunSession&) = delete;

    comms::Robot& robot() { return robot_; }
    const std::string& mission() const { return mission_; }

    bool paused() const { return paused_; }
    void toggle_pause();
    int64_t elapsed_ms() const;
    float urc_volts();  // cached, read at most once a second

    struct Point {
        float x, y;  // mm
    };
    struct Cone {
        Point at;
        std::string name;
    };
    const std::vector<Point>& trail() const { return trail_; }
    const std::vector<Cone>& reached() const { return reached_; }
    float walked_mm() const { return walked_mm_; }
    int avoided() const { return avoided_; }

private:
    void on_packet(const comms::Telemetry& t);

    board::Board& board_;
    comms::Robot& robot_;
    std::string mission_;
    int listener_ = 0;

    bool paused_ = true;
    int64_t run_ms_ = 0;
    int64_t running_since_us_ = 0;
    float urc_volts_ = 0;
    int64_t urc_volts_at_us_ = 0;

    std::vector<Point> trail_;
    std::vector<Cone> reached_;
    float walked_mm_ = 0;
    int avoided_ = 0;
    std::string last_target_;
    bool has_last_target_ = false;
    Point last_target_at_{0, 0};
    bool avoiding_ = false;
};

// RUN on one of Roz's missions: build the run chain (sending MISSION-STARTED).
ChainPtr make_roz_run(board::Board& b, comms::Robot& robot, const std::string& mission,
                      const std::string& category = "");

}  // namespace ui
