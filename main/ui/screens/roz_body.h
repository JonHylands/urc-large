// Roz's body for the pages that draw it posed from its servos: the SENSORS
// screen's Servos page, and the SERVOS screen (roz_servos.cpp).
//
// Seen from above only 7 servos matter: each leg swings about its coxa pivot,
// the head turns about the neck's base with Head Yaw, and the tail bends at
// Tail Base and Tail End. Seen from outside a leg, its femur and tibia bend
// it in its own vertical plane. Joints, pivots and signs come from Roz
// (python/roz/robot.py JOINT_DEFINITIONS, LEG_DEFINITIONS, do_leg_ik) and its
// log viewer. Checked on the robot (Jon, 2026-12-16/17): a higher Head Yaw
// turns the head left, a higher Tail Base or Tail End bends the tail right,
// and a higher Head Pitch tips the nose down. The rule behind them (Jon): an
// AX-12 seen from the front (the horn side) turns clockwise as its position
// rises; which way that moves Roz depends on how the servo is mounted.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "lvgl.h"
#include "ui/images/roz_pose.h"
#include "ui/screens/roz_draw.h"
#include "ui/screens/roz_sensors.h"

namespace ui::roz_body {

using roz_draw::kDegToRad;

inline const lv_color_t kServo = lv_color_hex(0x2B3238);
inline const lv_color_t kEdge = lv_color_hex(0x8FA3AD);
inline const lv_color_t kBracket = lv_color_hex(0xC9D2D7);
inline const lv_color_t kPlate = lv_color_hex(0x7D8A92);
inline const lv_color_t kShell = lv_color_hex(0xA3AEB5);
inline const lv_color_t kShellEdge = lv_color_hex(0x5B6870);
inline const lv_color_t kHeadPlate = lv_color_hex(0x2E3A40);

struct Vec {
    float x, y;  // body frame mm: x forward, y right
};

inline Vec lerp(Vec a, Vec b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }

// Rotate q about o by deg (positive = clockwise from above, toward the right).
inline Vec turn(Vec q, Vec o, float deg) {
    const float t = deg * kDegToRad, c = std::cos(t), s = std::sin(t);
    return {o.x + (q.x - o.x) * c - (q.y - o.y) * s, o.y + (q.x - o.x) * s + (q.y - o.y) * c};
}

inline constexpr float kUnitsPerRad = 180.0f / float(M_PI) * 1023.0f / 300.0f;
inline constexpr float kDegPerUnit = 300.0f / 1024.0f;

// Every servo by id - 1: Roz's name, neutral position and sign.
struct Joint {
    const char* name;
    int neutral, sign;
};
inline constexpr Joint kJoints[RozServos::kCount] = {
    {"LF Coxa", 673, -1},  {"RF Coxa", 350, 1},   {"LF Femur", 431, -1}, {"RF Femur", 591, 1},
    {"LF Tibia", 431, 1},  {"RF Tibia", 591, -1}, {"LR Coxa", 350, 1},   {"RR Coxa", 673, -1},
    {"LR Femur", 431, -1}, {"RR Femur", 591, 1},  {"LR Tibia", 431, 1},  {"RR Tibia", 591, -1},
    {"Head Yaw", 511, 1},  {"Tail Base", 511, 1}, {"Tail End", 511, 1},  {"Head Pitch", 511, 1},
};

// A joint's angle from its neutral, radians, as Roz's RobotJoint.position_to_angle.
inline float joint_angle(int id, int pos) {
    const Joint& j = kJoints[id - 1];
    return float(j.sign) * float(pos - j.neutral) / kUnitsPerRad;
}

// The legs: LF, RF, LR, RR, with their servo ids (coxa, femur, tibia).
struct Leg {
    const char* name;
    const char* long_name;
    int ids[3];
    int x_sign, y_sign;
    Vec pivot;  // the coxa's axis
};
inline constexpr Leg kLegs[4] = {
    {"LF", "front left", {1, 3, 5}, 1, -1, {84, -49}},
    {"RF", "front right", {2, 4, 6}, 1, 1, {84, 49}},
    {"LR", "rear left", {7, 9, 11}, -1, -1, {-84, -49}},
    {"RR", "rear right", {8, 10, 12}, -1, 1, {-84, 49}},
};
inline constexpr float kCoxaMm = 52, kFemurMm = 68, kTibiaMm = 82;
inline constexpr float kReach = 107.7f;            // hip to the foot at rest, from above
inline constexpr float kRestCoxa = 0.380506377f;   // atan2(40, 100): the coxa at rest
inline constexpr Vec kNeck = {roz_pose_geom::kNeckPivotMm, 0};
inline constexpr Vec kTailBase = {-123, 0};

// The pose seen from above.
struct Pose {
    Vec hip[4], foot[4];
    float head_yaw = 0;  // degrees, + = right
    Vec tail_joint, tail_tip;
};

// pose: LF, RF, LR, RR coxa, head yaw, tail base, tail end (servo positions),
// or nullptr for Roz at rest.
inline Pose pose_from(const std::array<int, 7>* pose) {
    Pose p;
    for (int i = 0; i < 4; ++i) {
        const Leg& l = kLegs[i];
        const float a = pose ? joint_angle(l.ids[0], (*pose)[i]) : kRestCoxa;
        p.hip[i] = l.pivot;
        p.foot[i] = {l.pivot.x + kReach * float(l.x_sign) * std::sin(a),
                     l.pivot.y + kReach * float(l.y_sign) * std::cos(a)};
    }
    const int yaw = pose ? (*pose)[4] : 511, base = pose ? (*pose)[5] : 511, end = pose ? (*pose)[6] : 511;
    p.head_yaw = -float(yaw - 511) * kDegPerUnit;
    const float b1 = float(base - 511) * kDegPerUnit, b2 = float(end - 511) * kDegPerUnit;
    p.tail_joint = turn({-188, 0}, kTailBase, -b1);  // the tail points back: a right bend is -angle
    p.tail_tip = turn({p.tail_joint.x - 134, p.tail_joint.y}, p.tail_joint, -(b1 + b2));
    return p;
}

inline Pose pose_from(const RozSensors& s) { return pose_from(s.has_pose ? &s.pose : nullptr); }

// The 7 pose servos from a servos packet's positions, if it had them all.
inline bool pose_from_servos(const RozServos& sv, std::array<int, 7>& out) {
    if (!sv.has || !sv.has_pos) return false;
    static constexpr int kIds[7] = {1, 2, 7, 8, 13, 14, 15};
    for (int i = 0; i < 7; ++i) {
        if (sv.pos[kIds[i] - 1] < 0) return false;
        out[i] = sv.pos[kIds[i] - 1];
    }
    return true;
}

// Body-frame bounding box of the posed Roz, as its centre.
inline Vec bbox_centre(const Pose& p) {
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    const auto add = [&](Vec v, float pad) {
        x0 = std::min(x0, v.x - pad), x1 = std::max(x1, v.x + pad);
        y0 = std::min(y0, v.y - pad), y1 = std::max(y1, v.y + pad);
    };
    // The head's outline, roughly: the nose and the two rear lobes, turned.
    static constexpr Vec kHead[] = {{335, -26}, {335, 26}, {247, -74}, {247, 74}, {211, -55}, {211, 55}};
    for (Vec v : kHead) add(turn(v, kNeck, p.head_yaw), 0);
    for (Vec v : {Vec{35, -104}, Vec{35, 104}, Vec{-40, -104}, Vec{-40, 104}}) add(v, 0);  // the capsule
    for (int i = 0; i < 4; ++i) add(p.foot[i], 15);
    add(p.tail_tip, 15);
    return {(x0 + x1) / 2, (y0 + y1) / 2};
}

// A leg in its own vertical plane, from its coxa's axis: (out, up) mm of the
// femur's joint, the knee (tibia's joint) and the foot. The inverse of
// RozLeg.do_leg_ik: the femur's angle is above the horizon, and the knee's
// inside angle is the tibia's angle + 90 degrees.
struct LegSide {
    float ax, ay, bx, by, cx, cy;
};
inline LegSide leg_side(float femur, float tibia) {
    LegSide s;
    s.ax = kCoxaMm, s.ay = 0;
    s.bx = s.ax + kFemurMm * std::cos(femur), s.by = kFemurMm * std::sin(femur);
    const float d = femur + tibia - float(M_PI) / 2;
    s.cx = s.bx + kTibiaMm * std::cos(d), s.cy = s.by + kTibiaMm * std::sin(d);
    return s;
}

// A leg's femur and tibia angles at rest (the standing pose's foot, 40, 100, 90).
inline constexpr float kRestFemur = -0.130396f, kRestTibia = -0.013015f;

}  // namespace ui::roz_body
