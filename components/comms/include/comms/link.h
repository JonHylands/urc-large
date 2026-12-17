// ESP-NOW link to the robots, speaking the MicroPython URC's protocol: one
// JSON object per packet. Packets longer than ESP-NOW's 250 bytes (up to
// about 3.9 KB) are split into fragments and rejoined (comms/fragment.h).
//
// The packets themselves are defined once, in protocol/urc_protocol.schema.json
// (the reference: docs/protocol.md). Change them there; the protocol tests check
// that every type sent or handled here is in it.
//
// Packets arrive in the WiFi task and are queued; poll() (run from an LVGL
// timer) applies them, so everything else here is used from the LVGL task.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "cJSON.h"
#include "comms/fragment.h"
#include "comms/missions.h"
#include "esp_err.h"

namespace comms {

using Mac = std::array<uint8_t, 6>;
std::string to_string(const Mac& mac);
bool is_zero(const Mac& mac);

// Latest values from a robot's telemetry. Each group has a has_* flag
// because robots send any subset of the keys.
struct Telemetry {
    bool has_volts = false;    float volts = 0;           // rv
    bool has_heading = false;  float heading = 0;         // heading, degrees
    bool has_pos = false;      float x = 0, y = 0;        // pos, robot's units (Roz: mm)
    bool has_target = false;   float tx = 0, ty = 0;      // t_pos
    std::string target_name;                              // t_name
    std::string nav;                                      // nav
    std::string state;                                    // state (Crawler FSM)
    bool has_obstacle = false; std::string obstacle;      // obstacle, as text: a count (the Crawler) or Roz's text
    bool has_gps = false;      int gps_sats = 0;          // gps_sc
                               int gps_fix = 0;           // gps_sf: 0 none, 1 GPS, 2 DGPS
    bool has_pid = false;      float pid_p = 0, pid_i = 0, pid_d = 0;
    bool has_ranges = false;   float ranges[5] = {};      // rng: F, FL, FR, L, R (mm)
    bool has_attitude = false; float pitch = 0, roll = 0; // att, degrees
    bool has_hottest = false;  float hottest_c = 0;       // ht [temp C, servo id]
                               int hottest_id = 0;
    std::string power;                                    // ps, e.g. "battery"
    bool has_loop = false;     float loop_ms = 0;         // lt
};

class Robot {
public:
    Robot(std::string name, const Mac& mac) : name_(std::move(name)), mac_(mac) {}

    const std::string& name() const { return name_; }
    const Mac& mac() const { return mac_; }
    bool configured() const { return !is_zero(mac_); }

    const Telemetry& telemetry() const { return t_; }
    void clear_telemetry() { t_ = Telemetry{}; }

    // Time since the last packet from this robot, in ms; < 0 if never heard.
    int64_t ms_since_heard() const;
    bool online(int64_t within_ms = 1500) const;
    // Whether the robot is running a mission, as far as the URC can tell: it
    // sent telemetry in the last 2 s (robots send it only while running), or
    // answered "busy" in the last 15 s and has sent no sensors since. The
    // SENSORS, SERVOS and POWER screens are only for between missions.
    bool in_mission() const;
    const std::string& busy_mission() const { return busy_mission_; }
    void clear_busy() { busy_us_ = 0; }
    int rssi() const { return rssi_; }
    uint32_t packets() const { return packets_; }

    // Which URC controls the robot (Roz: python/roz/control.py). A robot that
    // says hello (set_says_hello) gets {"type": "HELLO", "name": "URC ba:74"}
    // every 2 s, and answers with who has control. Unknown: it hasn't said
    // (an older robot, or not heard yet): act as if this URC has control.
    enum class Control { Unknown, Mine, Other };
    void set_says_hello(bool on) { says_hello_ = on; }
    bool says_hello() const { return says_hello_; }
    Control control() const;
    const std::string& controller_name() const { return control_by_; }
    // Asking for control: true while the controller has the question; the
    // count goes up each time the controller says no.
    bool control_asked() const { return control_asking_; }
    uint32_t control_refusals() const { return control_denied_; }
    void request_control();
    // Another URC asking us for control: its count goes up with each request.
    uint32_t control_requests() const { return request_seq_; }
    const std::string& requester_name() const { return request_name_; }
    void answer_control(bool allow);

    // What the robot says it can do (comms/missions.h), and its requests.
    const MissionCatalog& missions() const { return missions_; }
    void request_categories();
    void request_missions(const std::string& category);
    // The latest calibration status (calib packets).
    const CalibStatus& calib() const { return calib_; }
    void reset_calib() { calib_.reset(); }

    // Send a JSON object. Returns false if it couldn't be queued.
    bool send(const cJSON* packet);
    // Convenience: {"type": type} plus any fields already in `extra`.
    bool send_type(const char* type, cJSON* extra = nullptr);

private:
    friend class Link;
    void apply(const cJSON* packet, int rssi);

    std::string name_;
    Mac mac_;
    Telemetry t_;
    int64_t last_rx_us_ = 0;
    bool says_hello_ = false;
    int64_t hello_us_ = 0;      // the last HELLO sent
    int64_t control_us_ = 0;    // the last "control" packet
    bool control_mine_ = false, control_asking_ = false;
    uint32_t control_denied_ = 0;
    std::string control_by_;
    uint32_t request_seq_ = 0;
    std::string request_urc_, request_name_;
    int64_t telemetry_us_ = 0;  // the last untyped (telemetry) packet
    int64_t busy_us_ = 0;       // the last "busy" answer
    std::string busy_mission_;
    int rssi_ = 0;
    uint32_t packets_ = 0;
    frag::Joiner joiner_;  // rejoins this robot's long packets (Link::poll)
    MissionCatalog missions_;
    CalibStatus calib_;
};

class Link {
public:
    static Link& get();

    // Bring up WiFi (STA, not connected) and ESP-NOW on `channel`. Call once,
    // after nvs_flash_init().
    esp_err_t start(uint8_t channel = 1);
    bool started() const { return started_; }
    Mac own_mac() const { return own_mac_; }

    // Register a robot. A zero MAC is allowed (robot not configured yet):
    // it never receives, and send() fails.
    Robot& add_robot(const std::string& name, const Mac& mac);
    Robot* find(const std::string& name);

    // Drain received packets: update each matching robot's telemetry, then
    // call listeners. Call regularly from the LVGL task.
    void poll();

    // Called for every packet from a known robot, after its telemetry is
    // updated. Returns an id for unsubscribe().
    using Listener = std::function<void(Robot& robot, const cJSON* packet)>;
    int subscribe(Listener fn);
    void unsubscribe(int id);

    // Development: queue `json` as if `robot` had sent it (devconsole "rx").
    // Safe from any task. Returns false if there's no such robot or no room.
    // A long one is split like a real one; `skip_part` (testing) loses a fragment.
    bool inject(const std::string& robot, const char* json, int skip_part = -1);

    // Long packets from robots dropped because a fragment went missing.
    uint32_t fragments_dropped() const {
        uint32_t n = 0;
        for (auto& r : robots_) n += r->joiner_.drops();
        return n;
    }

    uint32_t dropped() const { return dropped_; }
    uint32_t tx_ok() const { return tx_ok_; }      // sends the peer acked
    uint32_t tx_failed() const { return tx_fail_; }  // sends with no ack

private:
    Link() = default;
    bool send_raw(const Mac& mac, const char* json);
    std::string own_name() const;  // "URC ba:74", for HELLO
    friend class Robot;

    bool started_ = false;
    Mac own_mac_{};
    std::vector<std::unique_ptr<Robot>> robots_;
    std::vector<std::pair<int, Listener>> listeners_;
    int next_listener_ = 1;
    uint32_t dropped_ = 0;
    uint32_t tx_ok_ = 0, tx_fail_ = 0;
    uint8_t tx_id_ = 0;  // id of the next long packet sent
};

}  // namespace comms
