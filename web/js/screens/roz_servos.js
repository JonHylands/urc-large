// Roz's SERVOS screen (main/ui/screens/roz_servos.cpp): a grid of all 16
// servos, and a page per servo. Both run on a SensorSession that asks Roz for
// servo packets every 200 ms rather than the SENSORS screen's 500 ms.

import { WindowChain, Navigator } from '../nav.js';
import { k, mix, polar, drawText, lineHeight, DEG_SIGN } from '../draw.js';
import { palette } from '../theme.js';
import { ROZ } from './roz_draw.js';
import { SensorSession, SensorPage, SERVO_COUNT, tempColor, voltsColor, drawTitle, drawNote, buttonRect } from './roz_page.js';

const SERVOS_MS = 200;

// Roz's joints by servo id (Roz/python/roz/robot.py JOINT_DEFINITIONS).
const JOINTS = [
  ['LF Coxa', 'coxa'], ['RF Coxa', 'coxa'], ['LF Femur', 'femur'], ['RF Femur', 'femur'],
  ['LF Tibia', 'tibia'], ['RF Tibia', 'tibia'], ['LR Coxa', 'coxa'], ['RR Coxa', 'coxa'],
  ['LR Femur', 'femur'], ['RR Femur', 'femur'], ['LR Tibia', 'tibia'], ['RR Tibia', 'tibia'],
  ['Head Yaw', 'yaw'], ['Tail Base', 'tail'], ['Tail End', 'end'], ['Head Pitch', 'pitch'],
];

// The grid: a column per leg (coxa, femur, tibia down it), then the head and tail.
const COLUMNS = ['LF', 'RF', 'LR', 'RR'];
const GRID = [[1, 2, 7, 8], [3, 4, 9, 10], [5, 6, 11, 12], [13, 16, 14, 15]];
const TILE_W = 76, TILE_H = 64, GAP = 6;
const GRID_X = 240 - (4 * TILE_W + 3 * GAP) / 2, GRID_Y = 106;

// A servo answered if it reported a voltage (Roz sends zeros, position -1, if not).
const answered = (sv, i) => sv.has && sv.volts[i] > 0;

// ---- the grid: every servo's temperature, torque and whether it answered ----

class ServoGridPage extends SensorPage {
  buildPage() {
    for (let r = 0; r < 4; r++) {
      for (let c = 0; c < 4; c++) {
        const id = GRID[r][c];
        this.addHit({
          rect: [GRID_X + c * (TILE_W + GAP), GRID_Y + r * (TILE_H + GAP), TILE_W, TILE_H],
          id,
          onTap: () => {
            console.log(`servo ${id} (${JOINTS[id - 1][0]})`);
            Navigator.get().push(this.session.addChain(makeServoPages(this.session, id - 1)));
          },
        });
      }
    }
    this.torque = this.addButton(buttonRect(168, 40, 392), () => {
      this.session.setTorque(!this.session.anyTorque());
      this.invalidate();
    }, () => this.session.servos.has);
  }

  paintPage(p) {
    const ctx = p.ctx;
    const sv = this.session.servos;
    drawTitle(ctx, 'SERVOS');
    COLUMNS.forEach((name, c) => {
      drawText(ctx, name, GRID_X + c * (TILE_W + GAP) + TILE_W / 2, GRID_Y - 20, { size: 14, color: k.dim, valign: 'top' });
    });
    for (const h of this.hits) {
      if (!h.id) continue;
      const i = h.id - 1;
      const ok = answered(sv, i);
      const col = ok ? tempColor(sv.temp[i]) : k.coneBgEdge;
      const on = ok && sv.torque[i];
      const none = sv.has && !ok; // Roz asked it and it didn't answer
      let [x, y, w, hh] = h.rect;
      const ctxSave = this.isPressed(h);
      if (ctxSave) { // LVGL's transform scale 240/256 while pressed
        const f = 240 / 256;
        ctx.save();
        ctx.translate(x + w / 2, y + hh / 2);
        ctx.scale(f, f);
        ctx.translate(-(x + w / 2), -(y + hh / 2));
      }
      // Filled: torque on (holding). Hollow: relaxed.
      p.rect(x, y, w, hh, { fill: on ? mix(k.coneBg, col, 96 / 255) : k.coneBg, radius: 10, border: 2, borderCol: col });
      drawText(ctx, `${h.id} ${JOINTS[i][1]}`, x + w / 2, y + 5, { size: 14, color: on ? palette.text : k.dim, valign: 'top' });
      const size = none ? 20 : 28;
      drawText(ctx, ok ? `${sv.temp[i]}${DEG_SIGN}` : none ? 'none' : '--', x + w / 2, y + hh - 6 - lineHeight(size),
        { size, color: ok ? palette.text : k.dim, valign: 'top' });
      if (ctxSave) ctx.restore();
    }
    this.drawButton(p, this.torque, this.session.anyTorque() || !sv.has ? 'RELAX ALL' : 'TORQUE ON');
  }
}

// ---- one servo: its position on a 300 degree dial, health, and torque ----

const DIAL = { x: 240, y: 218 };
const DIAL_R = 122, DIAL_W = 14;
// An AX-12 turns through 300 degrees, 0..1023: the dial leaves the bottom 60
// open (LVGL's 120..60 from 3 o'clock) and fills from the centre to the position.
const posAngle = (v) => 210 + (Math.min(Math.max(v, 0), 1023) / 1023) * 300;

class ServoPage extends SensorPage {
  constructor(id, session) {
    super(JOINTS[id - 1][0], session);
    this.id = id;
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
    if (this.session.fresh()) drawNote(ctx, `servo ${this.id} of ${SERVO_COUNT}`, 64); // else the "waiting" note

    const hasPos = ok && sv.has_pos && sv.pos[i] >= 0;
    const on = ok && sv.torque[i];
    const value = hasPos ? sv.pos[i] : 511;
    p.arc(DIAL, DIAL_R, DIAL_W, 210, 510, k.coneBgEdge, 255, true);
    const mid = posAngle(511.5), at = posAngle(value);
    if (Math.abs(at - mid) > 0.01) p.arc(DIAL, DIAL_R, DIAL_W, Math.min(mid, at), Math.max(mid, at), on ? ROZ : k.dim);
    if (hasPos) p.disc(polar(DIAL, at, DIAL_R - DIAL_W / 2), 9, palette.text);

    drawText(ctx, hasPos ? String(sv.pos[i]) : ok ? '?' : sv.has ? 'none' : '--', 240, DIAL.y - 40,
      { size: 48, color: hasPos ? palette.text : k.dim, valign: 'top' });
    const deg = hasPos ? `${(sv.pos[i] - 511) * 300 / 1024 >= 0 ? '+' : ''}${((sv.pos[i] - 511) * 300 / 1024).toFixed(1)}${DEG_SIGN}`
      : ok ? 'Roz sends no positions' : sv.has ? "didn't answer" : '';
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

function makeServoPages(session, start) {
  const pages = [];
  for (let id = 1; id <= SERVO_COUNT; id++) pages.push(new ServoPage(id, session));
  return new WindowChain('ROZ servo', pages, start);
}

export function makeRozServos(robot) {
  const session = new SensorSession(robot, SERVOS_MS);
  return session.addChain(new WindowChain('ROZ servos', [new ServoGridPage('Servos', session)]));
}
