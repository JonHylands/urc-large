// Roz's SENSORS screen (main/ui/screens/roz_sensors.cpp): a chain of six
// pages (ranges, range history, IMU, flow, power, servos) on one
// SensorSession. Opening it sends SENSORS-START (repeated while nothing
// arrives); leaving sends SENSORS-STOP. The SERVOS screen is roz_servos.js.

import { WindowChain } from '../nav.js';
import { k, mix, polar, wrap360, drawText, textWidth, lineHeight, DEG, DEG_SIGN } from '../draw.js';
import { palette } from '../theme.js';
import * as images from '../images.js';
import { topdown, pose as poseGeom } from '../roz_geom.js';
import { C, RANGE_MAX_MM, CONE_MAX, CONE_HALF, OBSTACLE_MM, rangeColor, drawAttitude } from './roz_draw.js';
import { SensorSession, SensorPage, HISTORY, tempColor, voltsColor, drawTitle, drawNote, buttonRect } from './roz_page.js';
import { makeRozServos } from './roz_servos.js';

const LH14 = lineHeight(14), LH20 = lineHeight(20);
const round = Math.round;

// ---- 1. ranges: the five cones, averaged fill, latest reading as a line ----

class RangesPage extends SensorPage {
  static HEAD = { x: C, y: 236 };

  origin(i) {
    const sn = topdown.sensors[i];
    return { x: RangesPage.HEAD.x + round(sn.dx), y: RangesPage.HEAD.y + round(sn.dy) };
  }

  paintPage(p) {
    const ctx = p.ctx;
    const s = this.s;
    const conePx = (mm) => (Math.min(mm, RANGE_MAX_MM) / RANGE_MAX_MM) * CONE_MAX;
    for (let i = 0; i < 5; i++) p.wedge(this.origin(i), topdown.sensors[i].angle, CONE_HALF, CONE_MAX, k.coneBg);
    for (let i = 0; i < 5; i++) {
      const a = topdown.sensors[i].angle;
      p.dashedArc(this.origin(i), Math.trunc((OBSTACLE_MM / RANGE_MAX_MM) * CONE_MAX), a - CONE_HALF, a + CONE_HALF, 3, palette.alert, 153);
    }
    if (s.has_ranges) {
      for (let i = 0; i < 5; i++) {
        const a = topdown.sensors[i].angle;
        const mm = s.rng[i];
        const r = conePx(mm);
        const col = rangeColor(mm);
        p.wedge(this.origin(i), a, CONE_HALF, r, mix(k.coneBg, col, 0.5));
        p.wedgeOutline(this.origin(i), a, CONE_HALF, r, col, 2);
        p.arc(this.origin(i), Math.trunc(conePx(s.raw[i])) + 1, 3, a - CONE_HALF, a + CONE_HALF, k.text);
      }
    }
    const H = RangesPage.HEAD;
    p.image(images.rozTopdown, { x: H.x - topdown.anchorX + topdown.w / 2, y: H.y - topdown.anchorY + topdown.h / 2 });
    drawTitle(ctx, 'RANGES');
    if (s.has_ranges) {
      for (let i = 0; i < 5; i++) {
        const mm = s.rng[i];
        const sn = topdown.sensors[i];
        let r = Math.min((mm / RANGE_MAX_MM) * CONE_MAX, CONE_MAX) + 24;
        if (sn.angle === 90 || sn.angle === -90) r = Math.max(r, 80);
        const c = polar(this.origin(i), sn.angle, r);
        drawText(ctx, mm >= RANGE_MAX_MM ? 'clear' : String(round(mm)), round(c.x), round(c.y) - 8, { size: 20, color: rangeColor(mm) });
        drawText(ctx, `raw ${round(s.raw[i])}`, round(c.x), round(c.y) + 11, { size: 14, color: k.dim });
      }
    }
    drawNote(ctx, 'mm, averaged over 5 readings', 400);
    drawNote(ctx, 'bright line = latest reading', 422);
  }
}

// ---- 2. range history: a 10 s strip chart for each sensor ----

class HistoryPage extends SensorPage {
  paintPage(p) {
    const ctx = p.ctx;
    const X0 = 112, X1 = 350, TOP = 92, ROW = 62, H = 44;
    const NAMES = ['F', 'FL', 'FR', 'L', 'R'];
    drawTitle(ctx, 'RANGE HISTORY');
    for (let i = 0; i < 5; i++) {
      const y = TOP + i * ROW;
      p.rect(X0, y, X1 - X0 + 1, H + 1, { fill: k.coneBg, radius: 4 });
      const thr = y + H - Math.trunc((OBSTACLE_MM / RANGE_MAX_MM) * H);
      for (let x = X0; x < X1; x += 6) p.line({ x, y: thr }, { x: Math.min(x + 3, X1), y: thr }, palette.alert, 1, 153);
      drawText(ctx, NAMES[i], X0 - 8, y + 10, { size: 20, color: palette.label, align: 'right', valign: 'top' });

      const h = this.session.history(i);
      if (!h.length) {
        drawText(ctx, '--', X1 + 8, y, { size: 20, color: k.text, align: 'left', valign: 'top' });
        continue;
      }
      const now = h[h.length - 1];
      const col = rangeColor(now);
      if (h.length >= 2) {
        const yof = (mm) => y + H - Math.trunc((Math.min(mm, RANGE_MAX_MM) / RANGE_MAX_MM) * H);
        const step = (X1 - X0) / (HISTORY - 1);
        const x0 = X1 - step * (h.length - 1);
        p.polyline(h.map((mm, j) => ({ x: Math.trunc(x0 + step * j), y: yof(mm) })), col, 2);
      }
      drawText(ctx, now >= RANGE_MAX_MM ? 'clear' : String(round(now)), X1 + 8, y, { size: 20, color: col, align: 'left', valign: 'top' });
      drawText(ctx, `${round(Math.min(...h))}-${round(Math.max(...h))}`, X1 + 8, y + 24, { size: 14, color: k.dim, align: 'left', valign: 'top' });
    }
    drawNote(ctx, `last 10 s ${'•'} min-max under each`, 410);
  }
}

// ---- 3. IMU: attitude disc, yaw on the ring, (disabled) calibrate ----

class ImuPage extends SensorPage {
  buildPage() {
    // Calibration needs the BNO085 (the new head): the button is there but off.
    this.cal = this.addButton(buttonRect(180, 44, 338), () => {}, () => false);
  }

  paintPage(p) {
    const ctx = p.ctx;
    const s = this.s;
    const c = { x: C, y: C };
    p.ring(c, 226 + 12, 24, k.ring);
    p.triangle({ x: C, y: 28 }, { x: C - 8, y: 40 }, { x: C + 8, y: 40 }, palette.title);
    const h = s.has_imu ? s.yaw : 0;
    for (let d = 0; d < 360; d += 10) {
      const a = d - h;
      const major = d % 30 === 0;
      p.line(polar(c, a, 236), polar(c, a, major ? 224 : 230), major ? k.tickMajor : k.tickMinor, major ? 2 : 1);
    }
    ['0', '90', '180', '270'].forEach((m, i) => {
      const a = wrap360(i * 90 - h);
      if (a < 30 || a > 330) return;
      p.text(polar(c, a, 203), m, 14, i === 0 ? palette.alert : k.tickMajor);
    });
    drawAttitude(p, { x: C, y: 230 }, 92, s.has_imu ? s.pitch : 0, s.has_imu ? s.roll : 0);

    drawTitle(ctx, 'IMU', 44);
    const deg = (v) => `${round(v)}${DEG_SIGN}`;
    const yaw = s.has_imu ? `${round(wrap360(s.yaw)) % 360}${DEG_SIGN}` : '--';
    const yw = textWidth(yaw, 28);
    drawText(ctx, yaw, 254, 70, { size: 28, color: k.text, valign: 'top' });
    // YAW: its right edge 8 px left of the value, its bottom 5 px above the value's.
    const yawBottom = 70 + lineHeight(28);
    drawText(ctx, 'YAW', 254 - yw / 2 - 8, yawBottom - 5 - LH14, { size: 14, color: k.dim, align: 'right', valign: 'top' });
    for (const [name, x, v] of [['PITCH', 96, s.pitch], ['ROLL', 384, s.roll]]) {
      drawText(ctx, name, x, 222 - 12, { size: 14, color: k.dim });
      drawText(ctx, s.has_imu ? deg(v) : '--', x, 222 + 2, { size: 20, color: k.text, valign: 'top' });
    }
    this.drawButton(p, this.cal, 'CALIBRATE');
    drawNote(ctx, 'needs the BNO085 head', 392);
  }
}

// ---- 4. flow: the added-up flow as a trace, this reading as an arrow ----

const FLOW_O = { x: C, y: 236 };
const FLOW_RADIUS = 150;

class FlowPage extends SensorPage {
  ownsEdgePresses() { return true; } // a swipe mustn't also clear

  buildPage() {
    this.addHit({ screen: true, onTap: () => { this.session.clearFlow(); this.invalidate(); } });
  }

  paintPage(p) {
    const ctx = p.ctx;
    const s = this.s;
    const O = FLOW_O;
    for (let r = 50; r <= 150; r += 50) p.ring(O, r + 1, 2, k.ring);
    p.line({ x: O.x - 160, y: O.y }, { x: O.x + 160, y: O.y }, k.ring, 2);
    p.line({ x: O.x, y: O.y - 160 }, { x: O.x, y: O.y + 160 }, k.ring, 2);
    p.square(O, 5, k.text, 2);

    // The trace, scaled to fit inside FLOW_RADIUS (never up). Sensor x right, y up.
    const tr = this.session.trace;
    let far = 1;
    for (const q of tr) far = Math.max(far, Math.hypot(q.x, q.y));
    const kk = Math.min(1, FLOW_RADIUS / far);
    const at = (x, y) => ({ x: O.x + round(x * kk), y: O.y - round(y * kk) });
    const pts = [O, ...tr.map((q) => at(q.x, q.y))];
    p.polyline(pts, palette.label, 3);
    const prev = pts[pts.length - 1];
    if (s.has_flow) {
      const tip = { x: prev.x + round(s.flow_dx * 2), y: prev.y - round(s.flow_dy * 2) };
      if (Math.hypot(s.flow_dx, s.flow_dy) >= 1) {
        p.line(prev, tip, palette.title, 4);
        const ang = Math.atan2(s.flow_dx, s.flow_dy) / DEG;
        p.triangle(polar(tip, ang, 8), polar(tip, ang + 140, 9), polar(tip, ang - 140, 9), palette.title);
      }
      p.disc(prev, 5, palette.title);
    }

    drawTitle(ctx, 'FLOW');
    const t = this.session.flowTotal;
    const sign = (v) => (round(v) >= 0 ? '+' : '') + round(v);
    const values = s.has_flow ? [sign(s.flow_dx), sign(s.flow_dy), t < 1000 ? String(round(t)) : `${(t / 1000).toFixed(1)}k`] : ['--', '--', '--'];
    ['dX', 'dY', 'TOTAL'].forEach((n, i) => {
      drawText(ctx, n, 141 + i * 99, 374, { size: 14, color: k.dim });
      drawText(ctx, values[i], 141 + i * 99, 384, { size: 20, color: i < 2 ? palette.title : palette.label, valign: 'top' });
    });
    drawNote(ctx, `push Roz by hand ${'•'} tap to clear`, 418);
  }
}

// ---- 5. power and button ----

const G = { x: C, y: 200 };
const GR = 120;
const VMIN = 9.0, VMAX = 12.6, CUTOFF = 9.6, LOW = 10.5;
const LAMP = { x: C, y: 352 };
const vAngle = (v) => -120 + ((Math.min(Math.max(v, VMIN), VMAX) - VMIN) / (VMAX - VMIN)) * 240;

// LVGL's LV_SYMBOL_CHARGE and LV_SYMBOL_BATTERY_3, drawn.
function chargeSymbol(p, x, y, col) {
  p.polygon([{ x: x + 3, y: y - 13 }, { x: x - 8, y: y + 2 }, { x: x - 1, y: y + 2 }, { x: x - 4, y: y + 13 },
    { x: x + 8, y: y - 3 }, { x: x + 1, y: y - 3 }], col);
}
function batterySymbol(p, x, y, col) {
  p.rect(x - 15, y - 8, 27, 16, { radius: 3, border: 2, borderCol: col });
  p.rect(x + 12, y - 4, 3, 8, { fill: col, radius: 1 });
  p.rect(x - 12, y - 5, 16, 10, { fill: col, radius: 1 });
}

class PowerPage extends SensorPage {
  paintPage(p) {
    const ctx = p.ctx;
    const s = this.s;
    p.arc(G, GR + 9, 18, -120, 120, k.ring, 255, true);
    p.arc(G, GR + 9, 18, -120, vAngle(CUTOFF), palette.alert, 127);
    p.arc(G, GR + 9, 18, vAngle(CUTOFF), vAngle(LOW), palette.warning, 102);
    p.disc(LAMP, 30, k.coneBg, 255, 3, palette.button);
    if (s.has_volts && s.volts > VMIN) p.arc(G, GR + 9, 18, -120, vAngle(s.volts), voltsColor(s.volts), 255, true);
    p.disc(LAMP, 18, s.has_button && s.button ? palette.title : k.ring);

    drawTitle(ctx, 'POWER');
    drawText(ctx, 'SERVO BUS', 240, G.y - 70, { size: 14, color: k.dim, valign: 'top' });
    drawText(ctx, s.has_volts ? `${s.volts.toFixed(1)} V` : '--', 240, G.y - 50, { size: 40, color: k.text, valign: 'top' });
    const wall = s.power === 'wall';
    if (s.power) {
      const iy = G.y + 12 + lineHeight(28) / 2;
      if (wall) chargeSymbol(p, 240, iy, palette.title);
      else batterySymbol(p, 240, iy, palette.good);
    }
    drawText(ctx, s.power || '--', 240, G.y + 48, { size: 20, color: k.text, valign: 'top' });
    for (let v = 9; v <= 12; v++) {
      const c = polar(G, vAngle(v), GR - 28);
      drawText(ctx, String(v), c.x, c.y, { size: 14, color: k.dim });
    }
    drawText(ctx, 'BUTTON', 290, 334, { size: 14, color: k.dim, align: 'left', valign: 'top' });
    drawText(ctx, !s.has_button ? '--' : s.button ? 'PRESSED' : 'released', 290, 352,
      { size: 20, color: s.button ? palette.title : k.text, align: 'left', valign: 'top' });
    drawNote(ctx, 'min 9.6 V: Roz ends the mission below it', 404);
  }
}

// ---- 6. servos: Roz in his real pose, temperatures, torque ----
//
// Seen from above only 7 servos matter: each leg swings about its coxa pivot,
// the head turns about the neck's base with Head Yaw, and the tail bends at
// Tail Base and Tail End. Pivots and signs as Roz's log viewer.

const SERVO = 0x2b3238, EDGE = 0x8fa3ad, BRACKET = 0xc9d2d7, PLATE = 0x7d8a92, SHELL = 0xa3aeb5, SHELL_EDGE = 0x5b6870;

const lerp = (a, b, t) => ({ x: a.x + (b.x - a.x) * t, y: a.y + (b.y - a.y) * t });
// Rotate q about o by deg (positive = clockwise from above, toward the right).
function turn(q, o, deg) {
  const t = deg * DEG, c = Math.cos(t), s = Math.sin(t);
  return { x: o.x + (q.x - o.x) * c - (q.y - o.y) * s, y: o.y + (q.x - o.x) * s + (q.y - o.y) * c };
}

// LF, RF, LR, RR (robot.py JOINT_DEFINITIONS, LEG_DEFINITIONS).
const COXA = [
  { neutral: 673, sign: -1, xs: 1, ys: -1, pivot: { x: 84, y: -49 } },
  { neutral: 350, sign: 1, xs: 1, ys: 1, pivot: { x: 84, y: 49 } },
  { neutral: 350, sign: 1, xs: -1, ys: -1, pivot: { x: -84, y: -49 } },
  { neutral: 673, sign: -1, xs: -1, ys: 1, pivot: { x: -84, y: 49 } },
];
const UNITS_PER_RAD = (180 / Math.PI) * 1023 / 300;
const DEG_PER_UNIT = 300 / 1024;
const REACH = 107.7;
const NECK = { x: poseGeom.neckPivotMm, y: 0 };
const TAIL_BASE = { x: -123, y: 0 };
const LEG_IDS = [[1, 3, 5], [2, 4, 6], [7, 9, 11], [8, 10, 12]];

function poseFrom(s) {
  const p = { hip: [], foot: [] };
  for (let i = 0; i < 4; i++) {
    const c = COXA[i];
    const a = s.has_pose ? (c.sign * (s.pose[i] - c.neutral)) / UNITS_PER_RAD : Math.atan2(40, 100);
    p.hip[i] = c.pivot;
    p.foot[i] = { x: c.pivot.x + REACH * c.xs * Math.sin(a), y: c.pivot.y + REACH * c.ys * Math.cos(a) };
  }
  const yaw = s.has_pose ? s.pose[4] : 511, base = s.has_pose ? s.pose[5] : 511, end = s.has_pose ? s.pose[6] : 511;
  p.headYaw = -(yaw - 511) * DEG_PER_UNIT;
  const b1 = (base - 511) * DEG_PER_UNIT, b2 = (end - 511) * DEG_PER_UNIT;
  p.tailJoint = turn({ x: -188, y: 0 }, TAIL_BASE, -b1);
  p.tailTip = turn({ x: p.tailJoint.x - 134, y: p.tailJoint.y }, p.tailJoint, -(b1 + b2));
  return p;
}

function bboxCentre(p) {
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

// Text in coloured runs, left-aligned at (x, y top): [[text, colour], ...]. Returns the width.
function drawRuns(ctx, runs, x, y, size) {
  let at = x;
  for (const [t, col] of runs) at += drawText(ctx, t, at, y, { size, color: col, align: 'left', valign: 'top' });
  return at - x;
}

class ServosPage extends SensorPage {
  static S = poseGeom.pxPerMm;
  static AREA_TOP = 64;
  static AREA_BOTTOM = 350;

  constructor(name, session) {
    super(name, session);
    this.placed = false;
    this.cx = C;
    this.cy = C;
    this.pose = poseFrom(session.s);
  }

  buildPage() {
    this.torque = this.addButton(buttonRect(150, 38, 382), () => {
      this.session.setTorque(!this.session.anyTorque());
      this.invalidate();
    });
  }

  // Pose, and ease the drawing's centre toward the new pose's bounding box.
  refreshPage() {
    const S = ServosPage.S;
    this.pose = poseFrom(this.s);
    const mid = bboxCentre(this.pose);
    const tx = C - mid.y * S, ty = (ServosPage.AREA_TOP + ServosPage.AREA_BOTTOM) / 2 + mid.x * S;
    if (!this.placed) {
      this.cx = tx; this.cy = ty; this.placed = true;
    } else {
      this.cx += (tx - this.cx) * 0.25;
      this.cy += (ty - this.cy) * 0.25;
    }
  }

  screen(v) {
    const S = ServosPage.S;
    return { x: round(this.cx + v.y * S), y: round(this.cy - v.x * S) };
  }

  bar(p, a, b, w, fill, edge) {
    const px = Math.max(1, round(w * ServosPage.S));
    if (edge !== undefined) p.line(this.screen(a), this.screen(b), edge, px + 2);
    p.line(this.screen(a), this.screen(b), fill, px);
  }

  paintPage(p) {
    const ctx = p.ctx;
    const sv = this.session.servos;
    const pose = this.pose;
    const S = ServosPage.S;

    // Legs and tail.
    for (let i = 0; i < 4; i++) {
      const h = pose.hip[i], f = pose.foot[i];
      this.bar(p, h, lerp(h, f, 0.45), 30, SERVO, EDGE);
      this.bar(p, lerp(h, f, 0.38), lerp(h, f, 0.52), 30, BRACKET);
      this.bar(p, lerp(h, f, 0.55), f, 30, SERVO, EDGE);
      this.bar(p, lerp(h, f, 0.93), lerp(h, f, 1.03), 28, BRACKET);
    }
    const j = pose.tailJoint, t = pose.tailTip;
    this.bar(p, { x: -96, y: 0 }, TAIL_BASE, 32, SERVO, EDGE);
    this.bar(p, TAIL_BASE, j, 32, SERVO, EDGE);
    this.bar(p, j, lerp(j, t, 0.35), 26, PLATE, EDGE);
    this.bar(p, lerp(j, t, 0.35), t, 11, PLATE, EDGE);
    p.disc(this.screen(t), round(13 * S + 0.8), SHELL, 255, 1, SHELL_EDGE);

    // Body core, then the head turned about the neck.
    const c0 = this.screen({ x: 0, y: 0 });
    const core = images.rozPoseCore;
    p.image(core, { x: c0.x - round(poseGeom.core.centreX) + core.w / 2, y: c0.y - round(poseGeom.core.centreY) + core.h / 2 });
    const head = images.rozPoseHead;
    if (head.ready) {
      const pv = this.screen(NECK);
      ctx.save();
      ctx.translate(pv.x, pv.y);
      ctx.rotate(round(pose.headYaw * 10) / 10 * DEG);
      ctx.drawImage(head.el, -round(poseGeom.head.pivotX), -round(poseGeom.head.pivotY), head.w, head.h);
      ctx.restore();
    }

    // A dot per servo: filled = torque on.
    const dot = (id, at) => {
      const col = sv.has ? tempColor(sv.temp[id - 1]) : k.dim;
      const on = sv.has && sv.torque[id - 1];
      p.disc(this.screen(at), 7, on ? col : k.coneBg, 255, 3, col);
    };
    for (let i = 0; i < 4; i++) {
      const h = pose.hip[i], f = pose.foot[i];
      dot(LEG_IDS[i][0], h);
      dot(LEG_IDS[i][1], lerp(h, f, 0.45));
      dot(LEG_IDS[i][2], lerp(h, f, 0.8));
    }
    dot(13, turn({ x: 150, y: 0 }, NECK, pose.headYaw));
    dot(16, turn({ x: 235, y: 0 }, NECK, pose.headYaw));
    dot(14, TAIL_BASE);
    dot(15, pose.tailJoint);

    drawTitle(ctx, 'SERVOS');
    const LEGS = ['LF', 'RF', 'LR', 'RR'], JOINTS = ['coxa', 'femur', 'tibia'];
    const CARD = [{ x: 42, y: 118 }, { x: 338, y: 118 }, { x: 42, y: 268 }, { x: 338, y: 268 }];
    for (let i = 0; i < 4; i++) {
      drawText(ctx, LEGS[i], CARD[i].x, CARD[i].y, { size: 20, color: palette.label, align: 'left', valign: 'top' });
      for (let jj = 0; jj < 3; jj++) {
        const y = CARD[i].y + 26 + jj * 19;
        const id = LEG_IDS[i][jj];
        drawText(ctx, JOINTS[jj], CARD[i].x, y, { size: 14, color: k.dim, align: 'left', valign: 'top' });
        drawText(ctx, sv.has ? `${sv.temp[id - 1]}${DEG_SIGN}` : '--', CARD[i].x + 100, y,
          { size: 14, color: sv.has ? tempColor(sv.temp[id - 1]) : k.dim, align: 'right', valign: 'top' });
      }
    }
    const temp = (id) => (sv.has ? [`${sv.temp[id - 1]}${DEG_SIGN}`, tempColor(sv.temp[id - 1])] : ['--', 0xeceff1]);
    drawRuns(ctx, [['head ', k.dim], temp(13), [' ', k.dim], temp(16)], 300, 70, 14);
    const tailRuns = [['tail ', k.dim], temp(14), [' ', k.dim], temp(15)];
    const tw = tailRuns.reduce((w, [s]) => w + textWidth(s, 14), 0);
    const tj = this.screen(pose.tailJoint);
    let tx = tj.x + 16;
    if (tx + tw > 330) tx = tj.x - 16 - tw; // the RR card is to the right
    drawRuns(ctx, tailRuns, Math.max(tx, 146), tj.y + 4, 14);

    // Legend: filled = torque on, hollow = relaxed.
    for (let i = 0; i < 2; i++) {
      const x = i === 0 ? 152 : 258;
      p.rect(x, 359, 11, 11, { fill: i === 0 ? palette.good : k.coneBg, radius: 6, border: 2, borderCol: palette.good });
      drawText(ctx, i === 0 ? 'torque on' : 'relaxed', i === 0 ? 168 : 274, 355, { size: 14, color: k.dim, align: 'left', valign: 'top' });
    }
    this.drawButton(p, this.torque, this.session.anyTorque() || !sv.has ? 'RELAX ALL' : 'TORQUE ON');
    if (sv.has) {
      const lo = Math.min(...sv.volts), hi = Math.max(...sv.volts);
      drawNote(ctx, `bus ${lo.toFixed(1)}-${hi.toFixed(1)} V`, 426);
    }
  }
}

// ---------------------------------------------------------------------------

export function makeRozSensors(robot) {
  const session = new SensorSession(robot);
  return session.addChain(new WindowChain('ROZ sensors', [
    new RangesPage('Ranges', session),
    new HistoryPage('Range history', session),
    new ImuPage('IMU', session),
    new FlowPage('Flow', session),
    new PowerPage('Power', session),
    new ServosPage('Servos', session),
  ]));
}

export { makeRozServos };
