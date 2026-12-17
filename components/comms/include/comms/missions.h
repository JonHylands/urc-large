// A robot's missions, as the robot describes them: categories (Normal,
// Calibration, Competition, ...), each with an accent and its missions, each
// with a description and the run screen to use.
//
//   URC -> robot   {"type": "MISSION-CATEGORIES"}
//   robot -> URC   {"type": "categories", "list": [{"name", "accent": "RRGGBB",
//                   "count", "desc"}, ...]}                      in display order
//   URC -> robot   {"type": "MISSION-LIST", "cat": name}
//   robot -> URC   {"type": "missions", "cat": name, "list": [{"name", "screen",
//                   "desc", "steps": [text, ...]}, ...]}
//
// Calibration missions (screen "calibrate") also exchange:
//   robot -> URC   {"type": "calib", "p": 0..100, "q": 0..3, "msg": text,
//                   "ready": bool, "saved": bool}              any subset
//   URC -> robot   {"type": "CALIBRATE-SAVE"}
//
// Replies can be long: they're split into fragments (comms/fragment.h).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "cJSON.h"

namespace comms {

struct Mission {
    std::string name;
    std::string screen;  // a run screen id; empty: the robot's default
    std::string desc;
    std::vector<std::string> steps;  // calibration instructions
};

enum class LoadState { Unasked, Loading, Ready, Failed };

struct MissionCategory {
    std::string name;
    std::string desc;
    bool has_accent = false;
    uint32_t accent = 0;  // 0xRRGGBB
    int count = 0;        // missions, as announced in the categories reply
    LoadState state = LoadState::Unasked;
    int64_t asked_us = 0;
    std::vector<Mission> missions;
};

struct CalibStatus {
    bool active = false;  // any calib packet since the last reset()
    int progress = 0;     // 0..100
    int quality = -1;     // 0..3, -1 unknown
    std::string msg;
    bool ready = false;   // enough to save
    bool saved = false;
    uint32_t seq = 0;     // bumped on every calib packet

    void reset() {
        const uint32_t s = seq;
        *this = CalibStatus{};
        seq = s + 1;
    }
};

class MissionCatalog {
public:
    // How long a request may go unanswered before it's marked Failed.
    static constexpr int64_t kTimeoutUs = 2'000'000;

    LoadState state() const { return state_; }
    const std::vector<MissionCategory>& categories() const { return categories_; }
    const MissionCategory* find(const std::string& name) const;
    // Bumped whenever anything here changes, so screens can tell.
    uint32_t version() const { return version_; }

    // Bookkeeping for requests (the Robot sends them).
    void asked(int64_t now_us);
    void asked(const std::string& category, int64_t now_us);
    // Mark overdue requests Failed.
    void expire(int64_t now_us);
    // Apply a "categories" or "missions" packet; returns whether it was one.
    bool apply(const cJSON* packet, const char* type);

private:
    MissionCategory* find_mut(const std::string& name);

    LoadState state_ = LoadState::Unasked;
    int64_t asked_us_ = 0;
    std::vector<MissionCategory> categories_;
    uint32_t version_ = 0;
};

}  // namespace comms
