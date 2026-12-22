// Roz's run screen (main/ui/screens/roz_run.cpp): three pages in a chain,
// swiped left/right while a mission runs.
//
//   radar  top-down Roz, its five range cones, a heading ring with the target
//   map    the walked trail, cones reached, the target, walking stats
//   body   pitch/roll horizon, servo bus, hottest servo, power, loop time
//
// One RunSession is shared by the pages. It sends MISSION-STARTED when it is
// made (RUN pressed) and MISSION-ENDED when the chain is popped (a swipe up
// from the bottom, held for a second). Every page: tap anywhere to pause or
// resume; paused shows an overlay.
//
// Roz's frame: pos and t_pos in mm, heading in degrees with 0 along +x and
// increasing toward +y. The map draws +y downward.

import { Window, WindowChain, Navigator } from '../nav.js';
import {
  k, mix, polar, wrap360, drawText, textWidth, lineHeight, playSymbol, chevron, pad2, DEG, DEG_SIGN,
} from '../draw.js';
import { palette } from '../theme.js';
import { Link } from '../link.js';
import * as backdrop from '../backdrop.js';
import { rozTopdown } from '../images.js';
import { topdown } from '../roz_geom.js';
import { urcVolts } from '../battery.js';
import { registerRunScreen } from './missions.js';
import { camera } from '../camera.js';
import { song } from '../song.js';
import {
  C, RANGE_MAX_MM, CONE_MAX, CONE_HALF, OBSTACLE_MM, ROZ, rangeColor, mmText, metresText, drawAttitude,
} from './roz_draw.js';

const REFRESH_MS = 200;
const LINK_TIMEOUT_MS = 1500;
const END_HOLD_MS = 1000;

const HEAD_X = C;
const HEAD_Y = 280;
const RING_R = 226;
const RING_WIDTH = 24;

// Roz sends a target even when it has none (Wander): an empty name means none.
const hasTarget = (t) => t.has_target && !!t.target_name;
const bearingDeg = (x, y, tx, ty) => wrap360(Math.atan2(ty - y, tx - x) / DEG);
const containsNoCase = (s, what) => s.toLowerCase().includes(what.toLowerCase());

// Text centred on (x, y) in a 14 px font: LVGL line heights.
const top = (y, size) => y + lineHeight(size) / 2;

// ---------------------------------------------------------------------------
// RunSession
// ---------------------------------------------------------------------------

class RunSession {
  constructor(robot, mission, category) {
    this.robot = robot;
    this.mission = mission;
    this.paused = true;
    this.runMs = 0;
    this.runningSince = 0;
    this.trail = [{ x: 0, y: 0 }]; // missions start at Roz's origin
    this.reached = [];
    this.walkedMm = 0;
    this.avoided = 0;
    this.lastTarget = '';
    this.hasLastTarget = false;
    this.lastTargetAt = { x: 0, y: 0 };
    this.avoiding = false;
    this.ended = false;

    robot.clearTelemetry();
    this.listener = Link.get().subscribe((r) => {
      if (r === robot) this.onPacket(r.telemetry);
    });
    const extra = { mission_name: mission };
    if (category) extra.cat = category;
    robot.sendType('MISSION-STARTED', extra);
    Navigator.get().setScreensaverEnabled(false);
    camera().missionOpened(robot, mission);
    song().missionOpened(robot, mission);
    console.log(`mission '${mission}' started (paused)`);
  }

  end() {
    if (this.ended) return;
    this.ended = true;
    Link.get().unsubscribe(this.listener);
    this.robot.sendType('MISSION-ENDED');
    Navigator.get().setScreensaverEnabled(true);
    camera().missionClosed();
    song().missionClosed();
    console.log(`mission '${this.mission}' ended after ${Math.trunc(this.elapsedMs() / 1000)} s, walked ${(this.walkedMm / 1000).toFixed(1)} m`);
  }

  togglePause() {
    const now = performance.now();
    if (this.paused) {
      this.runningSince = now;
    } else {
      this.runMs += now - this.runningSince;
      this.runningSince = 0;
    }
    this.paused = !this.paused;
    this.robot.sendType('MISSION-STATUS', { paused: this.paused });
    camera().missionRunning(!this.paused);
    song().missionRunning(!this.paused);
  }

  elapsedMs() {
    return this.runMs + (this.runningSince ? performance.now() - this.runningSince : 0);
  }

  onPacket(t) {
    if (t.has_pos) {
      const p = { x: t.x, y: t.y };
      const last = this.trail[this.trail.length - 1];
      const d = Math.hypot(p.x - last.x, p.y - last.y);
      if (d >= 30) { // mm: skip jitter
        this.walkedMm += d;
        this.trail.push(p);
        if (this.trail.length > 600) { // keep it bounded: drop every other point
          const thin = this.trail.filter((_, i) => i % 2 === 0);
          thin.push(this.trail[this.trail.length - 1]);
          this.trail = thin;
        }
      }
    }
    // A new target name means the previous one was reached.
    if (t.has_target) {
      if (this.hasLastTarget && t.target_name !== this.lastTarget && this.lastTarget) {
        this.reached.push({ at: this.lastTargetAt, name: this.lastTarget });
      }
      this.lastTarget = t.target_name;
      this.lastTargetAt = { x: t.tx, y: t.ty };
      this.hasLastTarget = true;
    }
    const avoiding = containsNoCase(t.nav, 'obstacle') || containsNoCase(t.nav, 'avoid');
    if (avoiding && !this.avoiding) this.avoided++;
    this.avoiding = avoiding;
  }
}

// ---------------------------------------------------------------------------
// RunPage: what every page shares (tap to pause, overlay, refresh timer)
// ---------------------------------------------------------------------------

class RunPage extends Window {
  constructor(name, session) {
    super(name);
    this.session = session;
    this.chain = null; // set by makeRozRun
  }

  popHoldMs() { return END_HOLD_MS; }
  popHoldHint() { return 'hold to end mission'; }
  ownsEdgePresses() { return true; } // a swipe must never toggle pause

  build() {
    this.addHit({ screen: true, onTap: () => { this.session.togglePause(); this.invalidate(); } });
  }

  onActivate() { this.every(REFRESH_MS, () => {}); }

  onDeactivate() {
    // The chain popped (not a swipe to another page): the mission is over.
    if (this.chain && !this.nav.stack.includes(this.chain)) this.session.end();
  }

  get robot() { return this.session.robot; }
  get t() { return this.session.robot.telemetry; }

  // Signal bars: 0 = none (stale), 3 = fresh (no RSSI over WiFi).
  linkBars() {
    const since = this.robot.msSinceHeard();
    return since < 0 || since > LINK_TIMEOUT_MS ? 0 : 3;
  }

  paint(p, now) {
    backdrop.paint(p.ctx, ROZ);
    this.paintPage(p, now);
    if (this.session.paused) this.paintOverlay(p);
  }

  paintOverlay(p) {
    const ctx = p.ctx;
    p.rect(0, 0, 480, 480, { fill: palette.background, opa: 178 });
    drawText(ctx, 'PAUSED', 240, top(92, 48), { size: 48, color: palette.alert });
    const ring = { x: 240, y: 160 + 66 };
    p.disc(ring, 66, mix(k.coneBg, palette.good, 0.08), 255, 4, palette.good);
    playSymbol(ctx, ring.x + 4, ring.y, palette.good, 22);
    const s = Math.trunc(this.session.elapsedMs() / 1000);
    const info = s === 0 ? this.session.mission : `${this.session.mission}  ${pad2(s / 60)}:${pad2(s % 60)} so far`;
    drawText(ctx, s === 0 ? 'tap anywhere to start' : 'tap anywhere to walk', 240, top(308, 20), { size: 20, color: k.text });
    drawText(ctx, info, 240, top(340, 20), { size: 20, color: k.dim });
    chevron(ctx, 'up', 240, 388 + 8, palette.warning, 255, 6);
    drawText(ctx, 'swipe up and hold to end', 240, 388 + 16 + 8, { size: 14, color: palette.warning });
  }
}

// ---------------------------------------------------------------------------
// Radar page
// ---------------------------------------------------------------------------

const conePx = (mm) => Math.max((Math.min(mm, RANGE_MAX_MM) / RANGE_MAX_MM) * CONE_MAX, 3);

function sensorAt(i) {
  const s = topdown.sensors[i];
  return { x: HEAD_X + Math.round(s.dx), y: HEAD_Y + Math.round(s.dy) };
}

class RadarPage extends RunPage {
  paintPage(p) {
    const ctx = p.ctx;
    const t = this.t;
    const c = { x: C, y: C };

    // The ring's band and the cones' backgrounds (baked on the URC).
    p.ring(c, RING_R + RING_WIDTH / 2, RING_WIDTH, k.ring);
    for (let i = 0; i < 5; i++) p.wedge(sensorAt(i), topdown.sensors[i].angle, CONE_HALF, CONE_MAX, k.coneBg);

    // Heading ring: it turns so Roz's heading is at the top. Roz's yaw is
    // relative to where it started, so it's marked in degrees, not N/E/S/W.
    const h = t.has_heading ? t.heading : 0;
    for (let deg = 0; deg < 360; deg += 10) {
      const major = deg % 30 === 0;
      const a = deg - h;
      p.line(polar(c, a, 236), polar(c, a, major ? 224 : 230), major ? k.tickMajor : k.tickMinor, major ? 2 : 1);
    }
    ['0', '90', '180', '270'].forEach((mark, i) => {
      const a = wrap360(i * 90 - h);
      if (a < 22 || a > 338 || (a > 136 && a < 224)) return;
      p.text(polar(c, a, 203), mark, 14, i === 0 ? palette.alert : k.tickMajor);
    });
    p.triangle({ x: C, y: 28 }, { x: C - 8, y: 40 }, { x: C + 8, y: 40 }, palette.title);

    const target = hasTarget(t) && t.has_pos && t.has_heading;
    if (target) {
      const rel = bearingDeg(t.x, t.y, t.tx, t.ty) - h;
      const m = polar(c, rel, RING_R);
      const tip = polar(m, rel, 11), back = polar(m, rel, -11);
      const l = polar(m, rel - 90, 9), r = polar(m, rel + 90, 9);
      p.triangle(tip, l, r, palette.title);
      p.triangle(back, l, r, palette.title);
    }

    // Range cones from the sensors on Roz's head.
    for (let i = 0; i < 5; i++) {
      const o = sensorAt(i);
      const a = topdown.sensors[i].angle;
      if (t.has_ranges) {
        const r = conePx(t.ranges[i]);
        const col = rangeColor(t.ranges[i]);
        p.wedge(o, a, CONE_HALF, r, mix(k.coneBg, col, 0.5));
        p.wedgeOutline(o, a, CONE_HALF, r, col, 2);
      } else {
        p.wedgeOutline(o, a, CONE_HALF, CONE_MAX, k.coneBgEdge, 1);
      }
      p.dashedArc(o, Math.trunc((OBSTACLE_MM / RANGE_MAX_MM) * CONE_MAX), a - CONE_HALF, a + CONE_HALF, 3, palette.alert, 153);
    }

    // Roz, its head's front edge where the cones start.
    const left = HEAD_X - topdown.anchorX, topY = HEAD_Y - topdown.anchorY;
    p.image(rozTopdown, { x: left + topdown.w / 2, y: topY + topdown.h / 2 });

    // Heading and navigator.
    const heading = t.has_heading ? `${Math.round(wrap360(t.heading)) % 360}${DEG_SIGN}` : '---';
    drawText(ctx, heading, 240, top(42, 28), { size: 28, color: k.text });
    drawText(ctx, t.nav, 240, top(76, 20), { size: 20, color: palette.label });

    // Target: name and distance beside its marker on the ring, clear of the
    // heading readout (top) and the status pill (bottom).
    if (target) {
      const rel = bearingDeg(t.x, t.y, t.tx, t.ty) - t.heading;
      let at = wrap360(rel);
      if (at > 180) at -= 360;
      const side = at < 0 ? -1 : 1;
      const mag = Math.abs(at);
      const lp = polar(c, side * (mag < 40 ? 40 : mag > 130 ? 130 : mag), 178);
      const lh = lineHeight(14);
      drawText(ctx, t.target_name || 'TARGET', lp.x, lp.y - lh / 2, { size: 14, color: palette.title });
      drawText(ctx, metresText(Math.hypot(t.tx - t.x, t.ty - t.y)), lp.x, lp.y + lh / 2, { size: 14, color: 0xeceff1 });
    }

    // Range numbers at the end of each cone.
    if (t.has_ranges) {
      for (let i = 0; i < 5; i++) {
        const s = topdown.sensors[i];
        const mm = t.ranges[i];
        let r = (Math.min(mm, RANGE_MAX_MM) / RANGE_MAX_MM) * CONE_MAX + 16;
        if (s.angle === -90 || s.angle === 90) r = Math.max(r, 64); // clear of the legs
        const lp = polar(sensorAt(i), s.angle, r);
        const text = mmText(mm);
        const w = textWidth(text, 14) + 6, hh = lineHeight(14);
        p.rect(lp.x - w / 2, lp.y - hh / 2, w, hh, { fill: palette.background, opa: 127, radius: 4 });
        drawText(ctx, text, lp.x, lp.y, { size: 14, color: rangeColor(mm) });
      }
    }

    // Status pill and power row (hidden behind the pause overlay).
    if (this.session.paused) return;
    const col = palette.good;
    const s = Math.trunc(this.session.elapsedMs() / 1000);
    p.rect(240 - 105, 386, 210, 38, { fill: mix(palette.background, col, 28 / 255), radius: 19, border: 2, borderCol: col });
    drawText(ctx, `RUNNING   ${pad2(s / 60)}:${pad2(s % 60)}`, 240, 386 + 19, { size: 20, color: col });

    const parts = [['ROZ ', k.dim], [t.has_volts ? `${t.volts.toFixed(1)}V` : '--', palette.good]];
    const urc = urcVolts(); // "URC 87%", or '' where the browser doesn't say
    if (urc) parts.push(['   URC ', k.dim], [urc.replace(/^URC /, ''), palette.good]);
    const total = parts.reduce((w, [s2]) => w + textWidth(s2, 14), 0);
    let x = 240 - 12 - total / 2;
    for (const [s2, colr] of parts) {
      drawText(ctx, s2, x, top(432, 14), { size: 14, color: colr, align: 'left' });
      x += textWidth(s2, 14);
    }
    const bars = this.linkBars();
    const bx = x + 10;
    for (let i = 0; i < 3; i++) {
      const bh = 5 + 4 * i;
      p.rect(bx + i * 7, 432 + 14 - bh, 4, bh, { fill: i < bars ? palette.good : palette.alert });
    }
  }
}

// ---------------------------------------------------------------------------
// Map page
// ---------------------------------------------------------------------------

const MAP_CY = 222;
const PX_PER_M = [120, 80, 60, 40, 30, 20, 15, 10, 6, 4, 2, 1];

// Three captioned values in a row `width` wide, spaced evenly (LVGL's flex SPACE_EVENLY).
function statRow(ctx, y, width, cells, nameSize = 14, valueSize = 20) {
  const widths = cells.map(([name, value]) => Math.max(textWidth(name, nameSize), textWidth(value, valueSize)));
  const gap = (width - widths.reduce((a, b) => a + b, 0)) / (cells.length + 1);
  let x = 240 - width / 2 + gap;
  cells.forEach(([name, value, col], i) => {
    const cx = x + widths[i] / 2;
    drawText(ctx, name, cx, top(y, nameSize), { size: nameSize, color: k.dim });
    drawText(ctx, value, cx, top(y + lineHeight(nameSize), valueSize), { size: valueSize, color: col });
    x += widths[i] + gap;
  });
}

class MapPage extends RunPage {
  constructor(name, session) {
    super(name, session);
    this.cx = 0;
    this.cy = 0;
    this.ppm = 40;
    this.gridM = 1;
  }

  // Choose a scale and centre so the trail, start, target and Roz all fit.
  fit() {
    const t = this.t;
    let x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    const add = (x, y) => {
      x0 = Math.min(x0, x); x1 = Math.max(x1, x);
      y0 = Math.min(y0, y); y1 = Math.max(y1, y);
    };
    for (const p of this.session.trail) add(p.x, p.y);
    for (const c of this.session.reached) add(c.at.x, c.at.y);
    if (hasTarget(t)) add(t.tx, t.ty);
    if (t.has_pos) add(t.x, t.y);
    this.cx = (x0 + x1) / 2;
    this.cy = (y0 + y1) / 2;
    const w = Math.max(x1 - x0, 1) / 1000, h = Math.max(y1 - y0, 1) / 1000;
    this.ppm = PX_PER_M.find((kk) => w * kk <= 280 && h * kk <= 230) ?? PX_PER_M[PX_PER_M.length - 1];
    this.gridM = this.ppm >= 15 ? 1 : this.ppm >= 4 ? 5 : 10;
  }

  toScreen(x, y) {
    return { x: C + Math.round(((x - this.cx) / 1000) * this.ppm), y: MAP_CY + Math.round(((y - this.cy) / 1000) * this.ppm) };
  }

  paintPage(p) {
    const ctx = p.ctx;
    const t = this.t;
    this.fit();

    // Grid, aligned to whole grid steps in Roz's frame.
    const step = this.gridM * this.ppm;
    const o = this.toScreen(0, 0);
    for (let x = ((o.x % step) + step) % step; x < 480; x += step) p.line({ x: Math.trunc(x), y: 0 }, { x: Math.trunc(x), y: 479 }, k.grid, 1);
    for (let y = ((o.y % step) + step) % step; y < 480; y += step) p.line({ x: 0, y: Math.trunc(y) }, { x: 479, y: Math.trunc(y) }, k.grid, 1);
    // Scale bar.
    const s0 = C - Math.trunc(step / 2), s1 = s0 + Math.trunc(step);
    p.line({ x: s0, y: 96 }, { x: s1, y: 96 }, k.text, 3);
    p.line({ x: s0, y: 90 }, { x: s0, y: 102 }, k.text, 2);
    p.line({ x: s1, y: 90 }, { x: s1, y: 102 }, k.text, 2);

    // Trail.
    const pts = this.session.trail.map((q) => this.toScreen(q.x, q.y));
    const atRoz = t.has_pos ? this.toScreen(t.x, t.y) : null;
    if (atRoz) pts.push(atRoz);
    p.polyline(pts, palette.label, 4, 204);

    p.square(o, 9, k.text, 3); // start
    for (const c of this.session.reached) p.disc(this.toScreen(c.at.x, c.at.y), 8, 0, 0, 2, palette.title);

    const target = hasTarget(t);
    const atTarget = target ? this.toScreen(t.tx, t.ty) : null;
    if (target) {
      p.disc(atTarget, 16, 0, 0, 2, palette.title);
      p.disc(atTarget, 6, palette.title);
      if (atRoz) p.dashedLine(atRoz, atTarget, palette.title, 2, 6, 6);
    }

    // Roz: an arrow along its heading (Roz 0 = +x = screen right).
    if (atRoz) {
      const hd = (t.has_heading ? t.heading : 0) + 90;
      const tip = polar(atRoz, hd, 16), back = polar(atRoz, hd, -6);
      const l = polar(atRoz, hd - 145, 14), rr = polar(atRoz, hd + 145, 14);
      p.triangle(tip, l, back, ROZ);
      p.triangle(tip, back, rr, ROZ);
    }

    // Labels.
    drawText(ctx, this.session.mission.toUpperCase(), 240, top(40, 20), { size: 20, color: palette.title });
    drawText(ctx, `${this.gridM} m`, C + Math.trunc(step / 2) + 8, top(87, 14), { size: 14, color: k.text, align: 'left' });
    if (target) drawText(ctx, t.target_name || 'TARGET', atTarget.x, atTarget.y + 28, { size: 14, color: palette.title });
    // A target at the start (heading home) is labelled already.
    if (!(target && Math.hypot(t.tx, t.ty) < 300)) drawText(ctx, 'START', o.x, o.y + 22, { size: 14, color: k.text });

    const toTarget = target && t.has_pos ? metresText(Math.hypot(t.tx - t.x, t.ty - t.y)) : '--';
    statRow(ctx, 372, 300, [
      ['walked', metresText(this.session.walkedMm), k.text],
      ['to target', toTarget, palette.title],
      ['avoided', `${this.session.avoided}x`, palette.warning],
    ]);
  }
}

// ---------------------------------------------------------------------------
// Body page
// ---------------------------------------------------------------------------

const DIAL_C = { x: C, y: 200 };

class BodyPage extends RunPage {
  paintPage(p) {
    const ctx = p.ctx;
    const t = this.t;
    const pitch = t.has_attitude ? t.pitch : 0;
    const roll = t.has_attitude ? t.roll : 0;

    drawAttitude(p, DIAL_C, 92, pitch, roll);
    // Roll scale above the disc, and its pointer.
    p.arc(DIAL_C, 106, 2, -40, 40, k.tickMinor);
    for (let a = -30; a <= 30; a += 10) p.line(polar(DIAL_C, a, 106), polar(DIAL_C, a, a % 30 ? 98 : 94), k.tickMajor, 2);
    const tip = polar(DIAL_C, roll, 108);
    const base = polar(DIAL_C, roll, 118);
    p.triangle(tip, polar(base, roll - 90, 6), polar(base, roll + 90, 6), palette.title);

    drawText(ctx, 'BODY', 240, top(40, 20), { size: 20, color: palette.title });
    const value = (name, x, y, text) => {
      drawText(ctx, name, x, y - 12, { size: 14, color: k.dim });
      drawText(ctx, text, x, top(y + 2, 28), { size: 28, color: k.text, maxWidth: 90 });
    };
    value('PITCH', 100, 196, t.has_attitude ? `${Math.round(t.pitch)}${DEG_SIGN}` : '--');
    value('ROLL', 380, 196, t.has_attitude ? `${Math.round(t.roll)}${DEG_SIGN}` : '--');

    const cells = [
      ['SERVO BUS', t.has_volts ? `${t.volts.toFixed(1)} V` : '--',
        t.has_volts ? (t.volts < 10.5 ? palette.alert : t.volts < 11.1 ? palette.warning : palette.good) : k.text],
      ['HOTTEST SERVO', t.has_hottest ? `${Math.round(t.hottest_c)}${DEG_SIGN}C  #${t.hottest_id}` : '--',
        t.has_hottest ? (t.hottest_c >= 65 ? palette.alert : t.hottest_c >= 50 ? palette.warning : palette.good) : k.text],
      ['POWER', t.power || '--', k.text],
      ['LOOP', t.has_loop ? `${t.loop_ms.toFixed(1)} ms` : '--',
        t.has_loop ? (t.loop_ms > 25 ? palette.warning : palette.good) : k.text],
    ];
    // A 300 px grid of 140 px cells, two to a row, 10 px between rows.
    const gap = (300 - 2 * 140) / 3;
    const rowH = lineHeight(14) + lineHeight(20) + 10;
    cells.forEach(([name, text, col], i) => {
      const cx = 240 - 150 + gap + (i % 2) * (140 + gap) + 70;
      const y = 318 + Math.trunc(i / 2) * rowH;
      drawText(ctx, name, cx, top(y, 14), { size: 14, color: k.dim });
      drawText(ctx, text, cx, top(y + lineHeight(14), 20), { size: 20, color: col, maxWidth: 140 });
    });
  }
}

// ---------------------------------------------------------------------------

export function makeRozRun(robot, mission, category = '') {
  const session = new RunSession(robot, mission, category);
  const pages = [
    new RadarPage(mission, session),
    new MapPage(`${mission} map`, session),
    new BodyPage(`${mission} body`, session),
  ];
  const chain = new WindowChain(`${mission} run`, pages);
  for (const page of pages) page.chain = chain;
  return chain;
}

registerRunScreen('roz-nav', (robot, category, mission) => makeRozRun(robot, mission.name, category));
