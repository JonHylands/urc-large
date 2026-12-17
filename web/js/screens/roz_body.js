// Roz's body for the pages that draw it posed from its servos
// (main/ui/screens/roz_body.h): the SENSORS screen's Servos page, and the
// SERVOS screen (roz_servos.js).
//
// Seen from above only 7 servos matter: each leg swings about its coxa pivot,
// the head turns about the neck's base with Head Yaw, and the tail bends at
// Tail Base and Tail End. Seen from outside a leg, its femur and tibia bend
// it in its own vertical plane. Checked on the robot: a higher Head Yaw turns
// the head left, a higher Tail Base or Tail End bends the tail right, and a
// higher Head Pitch tips the nose down. The rule behind them (Jon): an AX-12
// seen from the front (the horn side) turns clockwise as its position rises;
// which way that moves Roz depends on how the servo is mounted.

import { DEG } from '../draw.js';
import { pose as poseGeom } from '../roz_geom.js';

export const SERVO = 0x2b3238, EDGE = 0x8fa3ad, BRACKET = 0xc9d2d7, PLATE = 0x7d8a92, SHELL = 0xa3aeb5, SHELL_EDGE = 0x5b6870;
export const HEAD_PLATE = 0x2e3a40;

export const lerp = (a, b, t) => ({ x: a.x + (b.x - a.x) * t, y: a.y + (b.y - a.y) * t });
// Rotate q about o by deg (positive = clockwise from above, toward the right).
export function turn(q, o, deg) {
  const t = deg * DEG, c = Math.cos(t), s = Math.sin(t);
  return { x: o.x + (q.x - o.x) * c - (q.y - o.y) * s, y: o.y + (q.x - o.x) * s + (q.y - o.y) * c };
}

export const UNITS_PER_RAD = (180 / Math.PI) * 1023 / 300;
export const DEG_PER_UNIT = 300 / 1024;

// Every servo by id - 1: Roz's name, neutral position and sign.
export const JOINTS = [
  ['LF Coxa', 673, -1], ['RF Coxa', 350, 1], ['LF Femur', 431, -1], ['RF Femur', 591, 1],
  ['LF Tibia', 431, 1], ['RF Tibia', 591, -1], ['LR Coxa', 350, 1], ['RR Coxa', 673, -1],
  ['LR Femur', 431, -1], ['RR Femur', 591, 1], ['LR Tibia', 431, 1], ['RR Tibia', 591, -1],
  ['Head Yaw', 511, 1], ['Tail Base', 511, 1], ['Tail End', 511, 1], ['Head Pitch', 511, 1],
].map(([name, neutral, sign]) => ({ name, neutral, sign }));

// A joint's angle from its neutral, radians (Roz's RobotJoint.position_to_angle).
export function jointAngle(id, pos) {
  const j = JOINTS[id - 1];
  return (j.sign * (pos - j.neutral)) / UNITS_PER_RAD;
}

export const LEGS = [
  { name: 'LF', long: 'front left', ids: [1, 3, 5], xs: 1, ys: -1, pivot: { x: 84, y: -49 } },
  { name: 'RF', long: 'front right', ids: [2, 4, 6], xs: 1, ys: 1, pivot: { x: 84, y: 49 } },
  { name: 'LR', long: 'rear left', ids: [7, 9, 11], xs: -1, ys: -1, pivot: { x: -84, y: -49 } },
  { name: 'RR', long: 'rear right', ids: [8, 10, 12], xs: -1, ys: 1, pivot: { x: -84, y: 49 } },
];
export const COXA_MM = 52, FEMUR_MM = 68, TIBIA_MM = 82;
export const REACH = 107.7;          // hip to the foot at rest, from above
export const REST_COXA = Math.atan2(40, 100);
export const REST_FEMUR = -0.130396, REST_TIBIA = -0.013015;  // the standing foot (40, 100, 90)
export const NECK = { x: poseGeom.neckPivotMm, y: 0 };
export const TAIL_BASE = { x: -123, y: 0 };

// pose: [LF, RF, LR, RR coxa, head yaw, tail base, tail end] (servo positions), or null for at rest.
export function poseFrom(pose) {
  const p = { hip: [], foot: [] };
  for (let i = 0; i < 4; i++) {
    const l = LEGS[i];
    const a = pose ? jointAngle(l.ids[0], pose[i]) : REST_COXA;
    p.hip[i] = l.pivot;
    p.foot[i] = { x: l.pivot.x + REACH * l.xs * Math.sin(a), y: l.pivot.y + REACH * l.ys * Math.cos(a) };
  }
  const yaw = pose ? pose[4] : 511, base = pose ? pose[5] : 511, end = pose ? pose[6] : 511;
  p.headYaw = -(yaw - 511) * DEG_PER_UNIT;
  const b1 = (base - 511) * DEG_PER_UNIT, b2 = (end - 511) * DEG_PER_UNIT;
  p.tailJoint = turn({ x: -188, y: 0 }, TAIL_BASE, -b1); // the tail points back: a right bend is -angle
  p.tailTip = turn({ x: p.tailJoint.x - 134, y: p.tailJoint.y }, p.tailJoint, -(b1 + b2));
  return p;
}

export const poseFromSensors = (s) => poseFrom(s.has_pose ? s.pose : null);

// The 7 pose servos from a servos packet's positions, if it had them all.
export function poseFromServos(sv) {
  if (!sv.has || !sv.has_pos) return null;
  const out = [1, 2, 7, 8, 13, 14, 15].map((id) => sv.pos[id - 1]);
  return out.every((v) => v >= 0) ? out : null;
}

export function bboxCentre(p) {
  let x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
  const add = (v, pad) => {
    x0 = Math.min(x0, v.x - pad); x1 = Math.max(x1, v.x + pad);
    y0 = Math.min(y0, v.y - pad); y1 = Math.max(y1, v.y + pad);
  };
  const HEAD = [{ x: 335, y: -26 }, { x: 335, y: 26 }, { x: 247, y: -74 }, { x: 247, y: 74 }, { x: 211, y: -55 }, { x: 211, y: 55 }];
  for (const v of HEAD) add(turn(v, NECK, p.headYaw), 0);
  for (const v of [{ x: 35, y: -104 }, { x: 35, y: 104 }, { x: -40, y: -104 }, { x: -40, y: 104 }]) add(v, 0);
  for (let i = 0; i < 4; i++) add(p.foot[i], 15);
  add(p.tailTip, 15);
  return { x: (x0 + x1) / 2, y: (y0 + y1) / 2 };
}

// A leg in its own vertical plane, from its coxa's axis: (out, up) mm of the femur's
// joint (a), the knee (b) and the foot (c). The inverse of RozLeg.do_leg_ik.
export function legSide(femur, tibia) {
  const a = { x: COXA_MM, y: 0 };
  const b = { x: a.x + FEMUR_MM * Math.cos(femur), y: FEMUR_MM * Math.sin(femur) };
  const d = femur + tibia - Math.PI / 2;
  const c = { x: b.x + TIBIA_MM * Math.cos(d), y: b.y + TIBIA_MM * Math.sin(d) };
  return { a, b, c };
}
