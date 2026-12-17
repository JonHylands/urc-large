// Roz's SENSORS screens: a chain of six pages (ranges, range history, IMU,
// flow, power, servos) on one SensorSession.
//
// Opening the chain sends {"type":"SENSORS-START"}; while it's open Roz
// (lying down between missions) streams "sensors" packets at 10 Hz and
// "servos" at 2 Hz (see comms/link.h). Leaving sends SENSORS-STOP. START is
// repeated while nothing arrives, in case it was lost.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "board/board.h"
#include "comms/link.h"
#include "ui/nav/navigator.h"

namespace ui {

struct RozSensors {
    bool has_ranges = false;
    std::array<float, 5> rng{}, raw{};      // F, FL, FR, L, R (mm): averaged, latest
    bool has_imu = false;
    float pitch = 0, roll = 0, yaw = 0;     // degrees
    bool has_flow = false;
    float flow_dx = 0, flow_dy = 0;         // counts in the last reading
    bool has_volts = false;
    float volts = 0;
    std::string power;                      // "wall" / "battery"
    bool has_button = false;
    bool button = false;
    bool has_pose = false;
    std::array<int, 7> pose{};              // LF, RF, LR, RR coxa, head yaw, tail base, tail end
    int64_t at_us = 0;                      // when the last sensors packet came
};

struct RozServos {
    static constexpr int kCount = 16;       // servo ids 1..16
    bool has = false;
    std::array<int, kCount> temp{};         // C
    std::array<float, kCount> volts{};
    std::array<bool, kCount> torque{};
    int64_t at_us = 0;
};

class SensorSession {
public:
    static constexpr int kHistory = 100;    // range samples kept: 10 s at 10 Hz

    SensorSession(board::Board& b, comms::Robot& robot);
    ~SensorSession();
    SensorSession(const SensorSession&) = delete;
    SensorSession& operator=(const SensorSession&) = delete;

    comms::Robot& robot() { return robot_; }
    const RozSensors& sensors() const { return s_; }
    const RozServos& servos() const { return servos_; }
    bool fresh() const;  // a sensors packet in the last 1.5 s

    // Averaged range history for sensor i (F, FL, FR, L, R), oldest first.
    std::vector<float> history(int i) const;
    uint32_t history_count() const { return hist_count_; }  // readings so far: changes with each one

    // The flow sensor's readings added up since opening (or the last clear).
    struct FlowPoint {
        float x, y;
    };
    const std::vector<FlowPoint>& flow_trace() const { return trace_; }
    float flow_total() const { return flow_total_; }  // path length, counts
    void clear_flow();

    // All servos' torque: true if any is on. set_torque sends TORQUE and
    // shows the new state at once (the next servos packet confirms it).
    bool any_torque() const;
    void set_torque(bool on);

private:
    void on_packet(const cJSON* packet);
    void keep_alive();

    board::Board& board_;
    comms::Robot& robot_;
    int listener_ = 0;
    lv_timer_t* timer_ = nullptr;
    RozSensors s_;
    RozServos servos_;
    std::array<std::array<float, kHistory>, 5> hist_{};
    int hist_len_ = 0, hist_next_ = 0;
    uint32_t hist_count_ = 0;
    std::vector<FlowPoint> trace_;
    float flow_x_ = 0, flow_y_ = 0, flow_total_ = 0;
};

// The SENSORS chain for Roz.
ChainPtr make_roz_sensors(board::Board& b, comms::Robot& robot);

}  // namespace ui
