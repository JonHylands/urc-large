// Roz's SERVOS screen (main/ui/screens/roz_servos.cpp), on a SensorSession
// that asks Roz for servo packets every 200 ms rather than the SENSORS
// screen's 500 ms:
//
//   1. Roz from above, posed from its servos. Each part (the four legs, the
//      head, the tail) has a soft outline in the colour of its hottest servo;
//      tap one.
//   2. That part, posed live: a leg from outside (its femur and tibia bend
//      it), the head's yaw from above and pitch from the side, the tail from
//      above. The six part pages are one chain; each has a torque button for
//      just that part.
//   3. Tap a servo: its own page. Swiping there moves through the part's
//      other servos.

import { WindowChain, Navigator } from '../nav.js';
import { k, polar, drawText, textWidth, DEG, DEG_SIGN } from '../draw.js';
import { palette } from '../theme.js';
import * as images from '../images.js';
import { pose as poseGeom } from '../roz_geom.js';
import { C, ROZ } from './roz_draw.js';
import { SensorSession, SensorPage, SERVO_COUNT, tempColor, voltsColor, drawTitle, drawNote, buttonRect } from './roz_page.js';
import {
  SERVO, EDGE, BRACKET, PLATE, SHELL, SHELL_EDGE, HEAD_PLATE, lerp, turn, JOINTS, jointAngle, LEGS,
  REST_COXA, REST_FEMUR, REST_TIBIA, NECK, TAIL_BASE, DEG_PER_UNIT, poseFrom, poseFromServos, bboxCentre, legSide,
} from './roz_body.js';

const SERVOS_MS = 200;
const round = Math.round;

// A servo answered if it reported a voltage (Roz sends zeros, position -1, if not).
const answered = (sv, i) => sv.has && sv.volts[i] > 0;
const hasPosition = (sv, id) => answered(sv, id - 1) && sv.has_pos && sv.pos[id - 1] >= 0;

// ---- the parts: four legs, the head and the tail ----

const HEAD = 4, TAIL = 5;
const PARTS = [
  { name: 'LF', title: 'LF LEG', lower: 'front left leg', ids: [1, 3, 5] },
  { name: 'RF', title: 'RF LEG', lower: 'front right leg', ids: [2, 4, 6] },
  { name: 'LR', title: 'LR LEG', lower: 'rear left leg', ids: [7, 9, 11] },
  { name: 'RR', title: 'RR LEG', lower: 'rear right leg', ids: [8, 10, 12] },
  { name: 'HEAD', title: 'HEAD', lower: 'head', ids: [13, 16] },
  { name: 'TAIL', title: 'TAIL', lower: 'tail', ids: [14, 15] },
];

function hottest(sv, part) {
  let hot = -1;
  for (const id of PARTS[part].ids) if (answered(sv, id - 1)) hot = Math.max(hot, sv.temp[id - 1]);
  return hot;
}
const partTorque = (sv, part) => PARTS[part].ids.some((id) => answered(sv, id - 1) && sv.torque[id - 1]);
const partAnswered = (sv, part) => PARTS[part].ids.some((id) => answered(sv, id - 1));

// Relax a part if any of it holds, else hold all of it where it is.
function togglePartTorque(session, part) {
  const on = !partTorque(session.servos, part);
  for (const id of PARTS[part].ids) session.setTorque(on, id);
}

// Roz's 7 pose servos: from the sensors packet (10 Hz), or failing that the servos packet; null at rest.
function pose7(session) {
  if (session.s.has_pose) return session.s.pose;
  return poseFromServos(session.servos);
}

function segDistance(p, a, b) {
  const dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
  const t = len2 > 0 ? Math.max(0, Math.min(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2)) : 0;
  return Math.hypot(a.x + t * dx - p.x, a.y + t * dy - p.y);
}

// A servo's tap target: a soft ring round a dot, filled while it holds.
function drawTarget(p, c, sv, id) {
  const ok = answered(sv, id - 1);
  const col = ok ? tempColor(sv.temp[id - 1]) : k.dim;
  p.disc(c, 22, col, 51);
  p.ring(c, 22, 2, col, 153);
  p.disc(c, 9, ok && sv.torque[id - 1] ? col : k.coneBg, 255, 3, col);
}

// Text in coloured runs, aligned at x: [[text, colour], ...].
function drawRuns(ctx, runs, x, y, size, align = 'left') {
  const w = runs.reduce((sum, [t]) => sum + textWidth(t, size), 0);
  let at = align === 'left' ? x : align === 'right' ? x - w : x - w / 2;
  for (const [t, col] of runs) at += drawText(ctx, t, at, y, { size, color: col, align: 'left', valign: 'top' });
}

function tempRun(sv, id) {
  if (!answered(sv, id - 1)) return [sv.has ? 'none' : '--', k.dim];
  return [`${sv.temp[id - 1]}${DEG_SIGN}`, tempColor(sv.temp[id - 1])];
}

// ---- 1. pick a part: Roz from above ----

class PickPage extends SensorPage {
  static S = poseGeom.pxPerMm;
  static AREA_TOP = 64;
  static AREA_BOTTOM = 364;

  constructor(name, session) {
    super(name, session);
    this.placed = false;
    this.cx = C;
    this.cy = C;
    this.pressedPart = -1;
    this.pose = poseFrom(null);
  }

  buildPage() {
    this.addHit({
      rect: [40, 50, 400, 320],
      onPress: (pt) => { this.pressedPart = this.partAt(pt); },
      onRelease: () => { this.pressedPart = -1; },
      onTap: (pt) => {
        const part = this.partAt(pt);
        if (part < 0) return;
        console.log(`servos: ${PARTS[part].title}`);
        Navigator.get().push(this.session.addChain(makePartPages(this.session, part)));
      },
    });
    this.torque = this.addButton(buttonRect(150, 38, 396), () => {
      this.session.setTorque(!this.session.anyTorque());
      this.invalidate();
    });
  }

  refreshPage() {
    const S = PickPage.S;
    this.pose = poseFrom(pose7(this.session));
    const mid = bboxCentre(this.pose);
    const tx = C - mid.y * S, ty = (PickPage.AREA_TOP + PickPage.AREA_BOTTOM) / 2 + mid.x * S;
    if (!this.placed) {
      this.cx = tx; this.cy = ty; this.placed = true;
    } else {
      this.cx += (tx - this.cx) * 0.25;
      this.cy += (ty - this.cy) * 0.25;
    }
  }

  screen(v) {
    const S = PickPage.S;
    return { x: round(this.cx + v.y * S), y: round(this.cy - v.x * S) };
  }

  // Each part's outline on screen, and how wide it is.
  outline(part) {
    const pose = this.pose;
    if (part < 4) return { pts: [this.screen(pose.hip[part]), this.screen(pose.foot[part])], w: 40 };
    if (part === HEAD) {
      return { pts: [this.screen(turn({ x: 140, y: 0 }, NECK, pose.headYaw)), this.screen(turn({ x: 285, y: 0 }, NECK, pose.headYaw))], w: 76 };
    }
    return { pts: [this.screen({ x: -110, y: 0 }), this.screen(pose.tailJoint), this.screen(pose.tailTip)], w: 40 };
  }

  partAt(pt) {
    let best = -1, bestD = 1e9;
    for (let i = 0; i < PARTS.length; i++) {
      const { pts, w } = this.outline(i);
      for (let j = 1; j < pts.length; j++) {
        const d = segDistance(pt, pts[j - 1], pts[j]);
        if (d <= w / 2 + 10 && d < bestD) { best = i; bestD = d; }
      }
    }
    return best;
  }

  bar(p, a, b, w, fill, edge) {
    const px = Math.max(1, round(w * PickPage.S));
    if (edge !== undefined) p.line(this.screen(a), this.screen(b), edge, px + 2);
    p.line(this.screen(a), this.screen(b), fill, px);
  }

  paintPage(p) {
    const ctx = p.ctx;
    const sv = this.session.servos;
    const pose = this.pose;
    const S = PickPage.S;
    for (let i = 0; i < PARTS.length; i++) {
      const hot = hottest(sv, i);
      const { pts, w } = this.outline(i);
      p.polyline(pts, hot < 0 ? k.dim : tempColor(hot), w, i === this.pressedPart ? 102 : 51);
    }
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
    const c0 = this.screen({ x: 0, y: 0 });
    const core = images.rozPoseCore;
    p.image(core, { x: c0.x - round(poseGeom.core.centreX) + core.w / 2, y: c0.y - round(poseGeom.core.centreY) + core.h / 2 });
    drawHead(ctx, this.screen(NECK), pose.headYaw, 1);

    drawTitle(ctx, 'SERVOS');
    for (let i = 0; i < PARTS.length; i++) {
      const hot = hottest(sv, i);
      const runs = [[PARTS[i].name + ' ', palette.label], hot < 0 ? ['--', k.dim] : [`${hot}${DEG_SIGN}`, tempColor(hot)]];
      // Fixed places round the drawing, whatever the pose (lying down, the parts bunch up):
      // the legs in the corners, the head above, the tail at the bottom right.
      const SLOT = [[150, 150], [330, 150], [150, 290], [330, 290], [240, 80], [266, 336]];
      const [x, y] = SLOT[i];
      const align = i === HEAD ? 'center' : i === 0 || i === 2 ? 'right' : 'left';
      drawRuns(ctx, runs, x, i === HEAD || i === TAIL ? y : y - 12, 20, align);
    }
    drawNote(ctx, 'tap a leg, the head or the tail', 372);
    this.drawButton(p, this.torque, this.session.anyTorque() || !sv.has ? 'RELAX ALL' : 'TORQUE ON');
  }
}

// The top-down head image, turned about the neck's base at `pv`, scaled from the image's own scale.
function drawHead(ctx, pv, yaw, scale) {
  const head = images.rozPoseHead;
  if (!head.ready) return;
  ctx.save();
  ctx.translate(pv.x, pv.y);
  ctx.rotate(round(yaw * 10) / 10 * DEG);
  ctx.scale(scale, scale);
  ctx.drawImage(head.el, -round(poseGeom.head.pivotX), -round(poseGeom.head.pivotY), head.w, head.h);
  ctx.restore();
}

// ---- 2. a part's page: shared by the leg, head and tail pages ----

class PartPage extends SensorPage {
  constructor(part, session) {
    super(PARTS[part].title, session);
    this.part = part;
  }

  // Subclasses: buildPart(), paintPart(p), servoAt(pt) for taps on the drawing.
  buildPart() {}
  paintPart() {}
  servoAt() { return 0; }

  buildPage() {
    this.buildPart();
    this.torque = this.addButton(buttonRect(160, 38, 380), () => {
      togglePartTorque(this.session, this.part);
      this.invalidate();
    }, () => partAnswered(this.session.servos, this.part));
  }

  // Taps on the drawing (servoAt), over `rect`.
  addDrawing(rect) {
    this.addHit({ rect, onTap: (pt) => { const id = this.servoAt(pt); if (id) this.openServo(id); } });
  }

  openServo(id) {
    const k_ = PARTS[this.part].ids.indexOf(id);
    if (k_ < 0) return;
    console.log(`servo ${id} (${JOINTS[id - 1].name})`);
    Navigator.get().push(this.session.addChain(makeServoPages(this.session, this.part, k_)));
  }

  paintPage(p) {
    const sv = this.session.servos;
    this.paintPart(p);
    drawTitle(p.ctx, PARTS[this.part].title);
    drawNote(p.ctx, 'tap a servo', 354);
    const relax = this.part < 4 ? 'RELAX LEG' : this.part === HEAD ? 'RELAX HEAD' : 'RELAX TAIL';
    this.drawButton(p, this.torque, partTorque(sv, this.part) || !sv.has ? relax : 'TORQUE ON');
  }

  // A tile (a cell, or one of the head's views) that opens servo `id`.
  drawTile(p, h) {
    const [x, y, w, hh] = h.rect;
    p.rect(x, y, w, hh, { fill: k.coneBg, radius: h.radius, border: 2, borderCol: this.isPressed(h) ? palette.label : k.coneBgEdge });
  }
}

// ---- a leg, square on to its own plane, from outside ----

const LEG_K = 1.0; // px per mm

class LegPage extends PartPage {
  constructor(leg, session) {
    super(leg, session);
    this.leg = LEGS[leg];
    this.out = this.leg.ys > 0 ? 1 : -1;
    this.hip = { x: C - this.out * 100, y: 156 };
    this.coxa = REST_COXA;
    this.side_ = legSide(REST_FEMUR, REST_TIBIA);
  }

  side(v) { return { x: this.hip.x + this.out * v.x * LEG_K, y: this.hip.y - v.y * LEG_K }; }
  joints() { return [this.side({ x: 0, y: 0 }), this.side(this.side_.a), this.side(this.side_.b)]; }

  buildPart() {
    this.addDrawing([30, 50, 420, 216]);
    this.cells = [];
    for (let n = 0; n < 3; n++) {
      const kk = this.out > 0 ? n : 2 - n;
      const x = C + (n - 1) * 112;
      const id = this.leg.ids[kk];
      this.cells.push(this.addHit({ rect: [x - 52, 268, 104, 76], radius: 10, joint: kk, onTap: () => this.openServo(id) }));
    }
  }

  refreshPage() {
    const sv = this.session.servos, ids = this.leg.ids;
    this.coxa = REST_COXA;
    if (hasPosition(sv, ids[0])) this.coxa = jointAngle(ids[0], sv.pos[ids[0] - 1]);
    else if (this.s.has_pose) this.coxa = jointAngle(ids[0], this.s.pose[this.part]);
    const femur = hasPosition(sv, ids[1]) ? jointAngle(ids[1], sv.pos[ids[1] - 1]) : REST_FEMUR;
    const tibia = hasPosition(sv, ids[2]) ? jointAngle(ids[2], sv.pos[ids[2] - 1]) : REST_TIBIA;
    this.side_ = legSide(femur, tibia);
  }

  servoAt(pt) {
    const j = this.joints();
    let best = 0, bestD = 30;
    for (let kk = 0; kk < 3; kk++) {
      const d = Math.hypot(pt.x - j[kk].x, pt.y - j[kk].y);
      if (d < bestD) { best = this.leg.ids[kk]; bestD = d; }
    }
    return best;
  }

  paintPart(p) {
    const ctx = p.ctx;
    const sv = this.session.servos;
    const { a, b, c } = this.side_;
    const h = this.hip, o = this.out;
    // The body's edge: the chassis plate and the capsule, running off toward the far side.
    const bx = h.x - o * 16;
    p.line({ x: bx, y: h.y - 1 }, { x: bx - o * 170, y: h.y - 1 }, SHELL_EDGE, 48);
    p.line({ x: bx, y: h.y - 1 }, { x: bx - o * 170, y: h.y - 1 }, PLATE, 44);
    p.line({ x: bx + o * 4, y: h.y - 29 }, { x: bx - o * 170, y: h.y - 29 }, SHELL_EDGE, 24);
    p.line({ x: bx + o * 4, y: h.y - 29 }, { x: bx - o * 170, y: h.y - 29 }, SHELL, 21);
    // The floor: under the foot, or the belly if Roz is lying on it.
    const gy = Math.max(this.side(c).y, h.y + 24) + 6;
    p.dashedLine({ x: 64, y: gy }, { x: 416, y: gy }, k.coneBgEdge, 2, 6, 6);
    const bar = (u, v, w, fill, edge) => {
      if (edge !== undefined) p.line(this.side(u), this.side(v), edge, w + 2);
      p.line(this.side(u), this.side(v), fill, w);
    };
    const O = { x: 0, y: 0 };
    bar(O, a, 28, SERVO, EDGE);
    bar(lerp(O, a, 0.7), lerp(a, b, 0.15), 18, BRACKET);
    bar(a, b, 28, SERVO, EDGE);
    bar(lerp(a, b, 0.85), lerp(b, c, 0.15), 18, BRACKET);
    bar(b, lerp(b, c, 0.8), 24, SERVO, EDGE);
    bar(lerp(b, c, 0.75), c, 11, PLATE, EDGE);
    p.disc(this.side(c), 7, SHELL, 255, 2, SHELL_EDGE);
    this.joints().forEach((q, kk) => drawTarget(p, q, sv, this.leg.ids[kk]));

    // Inset over the body: the coxa from above (it turns about a vertical axis).
    const ci = { x: h.x - o * 40, y: 88 }, R = 24;
    p.disc(ci, R + 6, k.coneBg, 255, 2, k.coneBgEdge);
    p.line(ci, { x: ci.x - o * (R + 2), y: ci.y }, PLATE, 20, 178);
    p.line(ci, { x: ci.x + o * R * Math.cos(this.coxa), y: ci.y - this.leg.xs * R * Math.sin(this.coxa) }, EDGE, 6);
    const c0 = this.leg.ids[0] - 1;
    p.disc(ci, 4, answered(sv, c0) ? tempColor(sv.temp[c0]) : k.dim);

    if (this.session.fresh()) drawNote(ctx, `${this.leg.long}, from outside`, 62);
    const NAMES = ['COXA', 'FEMUR', 'TIBIA'];
    for (const cell of this.cells) {
      this.drawTile(p, cell);
      const [x, y, w] = cell.rect;
      const id = this.leg.ids[cell.joint];
      drawText(ctx, NAMES[cell.joint], x + w / 2, y + 4, { size: 14, color: palette.label, valign: 'top' });
      const [t, col] = tempRun(sv, id);
      drawText(ctx, t, x + w / 2, y + 22, { size: 20, color: col, valign: 'top' });
      const ang = hasPosition(sv, id) ? jointAngle(id, sv.pos[id - 1]) / DEG : null;
      drawText(ctx, ang === null ? '--' : `${ang >= 0 ? '+' : ''}${ang.toFixed(0)}${DEG_SIGN}`, x + w / 2, y + 48, { size: 14, color: k.dim, valign: 'top' });
    }
  }
}

// ---- the head: yaw from above, pitch from the right side ----

const YAW_TILE = { x: 146, y: 206 }, PITCH_TILE = { x: 334, y: 206 }, TILE_R = 96;
const HEAD_S = 0.5;                       // px per mm, from above
const PIVOT = { x: 146, y: 262 };         // the neck's base (yaw axis) on screen
const PITCH_AXIS = { x: 318, y: 214 };

class HeadPage extends PartPage {
  constructor(session) {
    super(HEAD, session);
    this.yaw = 0;
    this.pitch = 0;
  }

  buildPart() {
    this.tiles = [YAW_TILE, PITCH_TILE].map((c, i) => this.addHit({
      circle: [c.x, c.y, TILE_R], rect: [c.x - TILE_R, c.y - TILE_R, 2 * TILE_R, 2 * TILE_R], radius: TILE_R,
      onTap: () => this.openServo(i === 0 ? 13 : 16),
    }));
    for (const t of this.tiles) delete t.rect; // hit by the circle; drawn from it
  }

  refreshPage() {
    const sv = this.session.servos;
    this.yawPos = hasPosition(sv, 13) ? sv.pos[12] : this.s.has_pose ? this.s.pose[4] : null;
    this.yaw = this.yawPos === null ? 0 : -(this.yawPos - 511) * DEG_PER_UNIT;       // + = right
    this.pitchPos = hasPosition(sv, 16) ? sv.pos[15] : null;
    this.pitch = this.pitchPos === null ? 0 : -(this.pitchPos - 511) * DEG_PER_UNIT; // + = nose up (higher pitches down)
  }

  above(v) { return { x: PIVOT.x + v.y * HEAD_S, y: PIVOT.y - (v.x - NECK.x) * HEAD_S }; }
  pitched(x, y) {
    const t = -this.pitch * DEG, c = Math.cos(t), s = Math.sin(t);
    return { x: PITCH_AXIS.x + x * c - y * s, y: PITCH_AXIS.y + x * s + y * c };
  }

  paintPart(p) {
    const ctx = p.ctx;
    const sv = this.session.servos;
    for (const t of this.tiles) {
      const [x, y, r] = t.circle;
      p.disc({ x, y }, r, k.coneBg, 255, 2, this.isPressed(t) ? palette.label : k.coneBgEdge);
    }
    // From the right: the front of the body and the neck servo, then the head on its pitch servo.
    const a = PITCH_AXIS;
    p.line({ x: a.x - 22, y: a.y + 58 }, { x: a.x + 22, y: a.y + 58 }, PLATE, 30, 153);
    p.line({ x: a.x - 52, y: a.y + 21 }, { x: a.x, y: a.y + 21 }, EDGE, 28);
    p.line({ x: a.x - 52, y: a.y + 21 }, { x: a.x, y: a.y + 21 }, SERVO, 25);
    p.dashedLine({ x: a.x - 72, y: a.y }, { x: a.x + 104, y: a.y }, k.dim, 2, 4, 4);
    p.line(this.pitched(-30, 0), this.pitched(72, 0), EDGE, 19);
    p.line(this.pitched(-30, 0), this.pitched(72, 0), HEAD_PLATE, 16);
    p.disc(this.pitched(84, -1), 4, EDGE);
    drawTarget(p, a, sv, 16);
    // From above: the head on its yaw servo, straight ahead, and an arc out to where it points.
    drawHead(ctx, PIVOT, this.yaw, HEAD_S / poseGeom.pxPerMm);
    const R = 84;
    p.dashedLine(PIVOT, { x: PIVOT.x, y: PIVOT.y - R - 8 }, k.dim, 2, 4, 4);
    if (Math.abs(this.yaw) >= 1) p.arc(PIVOT, R + 2, 4, Math.min(0, this.yaw), Math.max(0, this.yaw), palette.label);
    drawTarget(p, this.above(turn({ x: 150, y: 0 }, NECK, this.yaw)), sv, 13);

    if (this.session.fresh()) drawNote(ctx, 'from above, from the right', 62);
    const sub = (pos, deg, neg, posName) => (pos === null ? '--' : `${pos}, ${Math.abs(deg).toFixed(0)}${DEG_SIGN} ${deg < 0 ? neg : posName}`);
    drawRuns(ctx, [['YAW ', palette.label], tempRun(sv, 13)], YAW_TILE.x, 306, 14, 'center');
    drawText(ctx, sub(this.yawPos, this.yaw, 'left', 'right'), YAW_TILE.x, 322, { size: 14, color: k.dim, valign: 'top' });
    drawRuns(ctx, [['PITCH ', palette.label], tempRun(sv, 16)], PITCH_TILE.x, 306, 14, 'center');
    drawText(ctx, sub(this.pitchPos, this.pitch, 'down', 'up'), PITCH_TILE.x, 322, { size: 14, color: k.dim, valign: 'top' });
  }
}

// ---- the tail, from above ----

const TAIL_S = 0.86;

class TailPage extends PartPage {
  constructor(session) {
    super(TAIL, session);
    this.pose = poseFrom(null);
    this.pos = [null, null];
  }

  buildPart() { this.addDrawing([40, 50, 400, 302]); }

  // Tail Base's servo starts (x -96 mm) at y 112; the body runs up off the top.
  screen(v) { return { x: C + v.y * TAIL_S, y: 112 + (-96 - v.x) * TAIL_S }; }
  joints() { return [this.screen(TAIL_BASE), this.screen(this.pose.tailJoint)]; }

  refreshPage() {
    const sv = this.session.servos;
    const pose = (pose7(this.session) || [0, 0, 0, 0, 511, 511, 511]).slice();
    for (let kk = 0; kk < 2; kk++) {
      const id = 14 + kk;
      this.pos[kk] = hasPosition(sv, id) ? sv.pos[id - 1] : this.s.has_pose ? this.s.pose[5 + kk] : null;
      if (this.pos[kk] !== null) pose[5 + kk] = this.pos[kk];
    }
    const known = this.pos[0] !== null || this.pos[1] !== null;
    this.pose = poseFrom(known ? pose : null);
    if (!this.s.has_pose) { // the rear legs at rest unless the pose came
      const rest = poseFrom(null);
      this.pose.foot[2] = rest.foot[2]; this.pose.foot[3] = rest.foot[3];
    }
  }

  servoAt(pt) {
    const j = this.joints();
    let best = 0, bestD = 34;
    for (let kk = 0; kk < 2; kk++) {
      const d = Math.hypot(pt.x - j[kk].x, pt.y - j[kk].y);
      if (d < bestD) { best = 14 + kk; bestD = d; }
    }
    return best;
  }

  paintPart(p) {
    const ctx = p.ctx;
    const sv = this.session.servos;
    const pose = this.pose;
    const bar = (u, v, w, fill, edge, opa = 255) => {
      const px = Math.max(1, round(w * TAIL_S));
      if (edge !== undefined) p.line(this.screen(u), this.screen(v), edge, px + 2, opa);
      p.line(this.screen(u), this.screen(v), fill, px, opa);
    };
    for (let i = 2; i < 4; i++) { // the rear legs, faded
      const h = pose.hip[i], f = pose.foot[i];
      bar(h, lerp(h, f, 0.45), 30, SERVO, EDGE, 127);
      bar(lerp(h, f, 0.55), f, 30, SERVO, EDGE, 127);
    }
    p.dashedLine(this.screen(TAIL_BASE), this.screen({ x: -420, y: 0 }), k.dim, 2, 4, 4);
    const j = pose.tailJoint, t = pose.tailTip;
    bar({ x: -96, y: 0 }, TAIL_BASE, 32, SERVO, EDGE);
    bar(TAIL_BASE, j, 32, SERVO, EDGE);
    bar(j, lerp(j, t, 0.35), 26, PLATE, EDGE);
    bar(lerp(j, t, 0.35), t, 11, PLATE, EDGE);
    p.disc(this.screen(t), round(13 * TAIL_S + 0.8), SHELL, 255, 1, SHELL_EDGE);
    const jj = this.joints();
    drawTarget(p, jj[0], sv, 14);
    drawTarget(p, jj[1], sv, 15);

    if (this.session.fresh()) drawNote(ctx, 'from above, head up', 62);
    for (let kk = 0; kk < 2; kk++) {
      const pos = this.pos[kk], bend = pos === null ? 0 : (pos - 511) * DEG_PER_UNIT; // + bends right
      const x = jj[kk].x - 34, y = jj[kk].y - 14;
      drawRuns(ctx, [[kk === 0 ? 'BASE ' : 'END ', palette.label], tempRun(sv, 14 + kk)], x, y, 14, 'right');
      drawText(ctx, pos === null ? '--' : `${pos}, ${Math.abs(bend).toFixed(0)}${DEG_SIGN} ${bend > 0 ? 'right' : 'left'}`, x, y + 16,
        { size: 14, color: k.dim, align: 'right', valign: 'top' });
    }
  }
}

// ---- 3. one servo: its position on a 300 degree dial, health, and torque ----

const DIAL = { x: 240, y: 218 };
const DIAL_R = 122, DIAL_W = 14;
// An AX-12 turns through 300 degrees, 0..1023: the dial leaves the bottom 60
// open (LVGL's 120..60 from 3 o'clock) and fills from the centre to the position.
const posAngle = (v) => 210 + (Math.min(Math.max(v, 0), 1023) / 1023) * 300;

class ServoPage extends SensorPage {
  constructor(id, caption, session) {
    super(JOINTS[id - 1].name, session);
    this.id = id;
    this.caption = caption;
  }

  buildPage() {
    this.torque = this.addButton(buttonRect(176, 42, 382), () => {
      const sv = this.session.servos;
      this.session.setTorque(!sv.torque[this.id - 1], this.id);
      this.invalidate();
    }, () => answered(this.session.servos, this.id - 1));
  }

  paintPage(p) {
    const ctx = p.ctx;
    const sv = this.session.servos;
    const i = this.id - 1;
    const ok = answered(sv, i);
    drawTitle(ctx, this.name.toUpperCase());
    if (this.session.fresh()) drawNote(ctx, this.caption, 64); // else the "waiting" note

    const hasPos = hasPosition(sv, this.id);
    const on = ok && sv.torque[i];
    const value = hasPos ? sv.pos[i] : 511;
    p.arc(DIAL, DIAL_R, DIAL_W, 210, 510, k.coneBgEdge, 255, true);
    const mid = posAngle(511.5), at = posAngle(value);
    if (Math.abs(at - mid) > 0.01) p.arc(DIAL, DIAL_R, DIAL_W, Math.min(mid, at), Math.max(mid, at), on ? ROZ : k.dim);
    if (hasPos) p.disc(polar(DIAL, at, DIAL_R - DIAL_W / 2), 9, palette.text);

    drawText(ctx, hasPos ? String(sv.pos[i]) : ok ? '?' : sv.has ? 'none' : '--', 240, DIAL.y - 40,
      { size: 48, color: hasPos ? palette.text : k.dim, valign: 'top' });
    let deg = ok ? 'Roz sends no positions' : sv.has ? "didn't answer" : '';
    if (hasPos) {
      const d = jointAngle(this.id, sv.pos[i]) / DEG;
      deg = `${d >= 0 ? '+' : ''}${d.toFixed(0)}${DEG_SIGN} from neutral`;
    }
    drawText(ctx, deg, 240, DIAL.y + 16, { size: 20, color: k.dim, valign: 'top' });

    const hasLoad = ok && sv.has_pos;
    const stats = [
      [ok ? `${sv.temp[i]}${DEG_SIGN}` : '--', ok ? tempColor(sv.temp[i]) : k.dim, 'temp'],
      [ok ? `${sv.volts[i].toFixed(1)} V` : '--', ok ? voltsColor(sv.volts[i]) : k.dim, 'volts'],
      [hasLoad ? `${Math.abs(sv.load[i])}%` : '--', !hasLoad ? k.dim : Math.abs(sv.load[i]) >= 80 ? palette.warning : palette.text, 'load'],
    ];
    stats.forEach(([text, col, name], kk) => {
      const x = 240 + (kk - 1) * 104;
      drawText(ctx, text, x, 320, { size: 20, color: col, valign: 'top' });
      drawText(ctx, name, x, 346, { size: 14, color: k.dim, valign: 'top' });
    });
    this.drawButton(p, this.torque, on ? 'RELAX' : 'TORQUE ON');
  }
}

function makeServoPages(session, part, start) {
  const p = PARTS[part];
  const pages = p.ids.map((id, kk) => new ServoPage(id, `${p.lower}, ${kk + 1} of ${p.ids.length}`, session));
  return new WindowChain('ROZ servo', pages, start);
}

function makePartPages(session, start) {
  const pages = [0, 1, 2, 3].map((i) => new LegPage(i, session));
  pages.push(new HeadPage(session), new TailPage(session));
  return new WindowChain('ROZ part', pages, start);
}

export function makeRozServos(robot) {
  const session = new SensorSession(robot, SERVOS_MS);
  return session.addChain(new WindowChain('ROZ servos', [new PickPage('Servos', session)]));
}
