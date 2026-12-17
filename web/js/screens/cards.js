// Menu cards (main/ui/screens/card_window.cpp and card_previews.cpp): each
// menu entry is a full-screen card in a window chain. A caption, a ticked
// dial with a preview inside, the entry's label and a status line, on the
// accent-tinted backdrop. Tap anywhere to open it; tap the label for its
// description, if it has one.

import { Window, WindowChain } from '../nav.js';
import { Painter, k, mix, tint, polar, drawText, textWidth, BULLET, DEG_SIGN, DEG } from '../draw.js';
import { palette } from '../theme.js';
import { Link } from '../link.js';
import * as backdrop from '../backdrop.js';
import { infoOverlay, infoGlyph } from './info.js';

const DIAL = { x: 240, y: 206 };
const DIAL_R = 122;
const CAPTION_Y = 48;
const LABEL_Y = 362;
const STATUS_Y = 404;
const ONLINE_MS = 3000;

export function drawTickRing(p, c, r, edge) {
  p.disc(c, r, k.coneBg, 255, 2, edge);
  for (let a = 0; a < 360; a += 5) {
    const major = a % 45 === 0;
    p.line(polar(c, a, r - (major ? 14 : 10)), polar(c, a, r - 4), major ? k.tickMajor : k.tickMinor, major ? 3 : 2);
  }
}

// item: {label, action, preview(p, c, accent), status(accent) -> {text, color}, info}
export class CardWindow extends Window {
  constructor(caption, accent, item) {
    super(item.label);
    this.caption = caption;
    this.accent = accent;
    this.item = item;
  }

  ownsEdgePresses() { return true; }

  build() {
    this.screenHit = this.addHit({
      screen: true,
      onTap: (pt) => {
        const it = this.item;
        if (it.info && Math.abs(pt.y - LABEL_Y) <= 32 && Math.abs(pt.x - 240) <= 170) {
          this.openOverlay(infoOverlay(it.label, it.info, this.accent));
          return;
        }
        if (it.action) it.action();
        else console.log(`${this.caption}: ${it.label} not ported yet`);
      },
    });
  }

  onActivate() { this.every(1000, () => {}); }

  paint(p) {
    const ctx = p.ctx;
    backdrop.paint(ctx, this.accent);
    const pressed = this.isPressed(this.screenHit);
    drawTickRing(p, DIAL, DIAL_R, pressed ? this.accent : k.ring);
    if (pressed) p.ring(DIAL, DIAL_R + 3, 4, this.accent);
    this.item.preview?.(p, DIAL, this.accent);

    drawText(ctx, this.caption, 240, CAPTION_Y, { size: 14, color: k.dim, spacing: 5 });
    let size = 40;
    let w = textWidth(this.item.label, size, 3);
    if (w > 340) {
      size = 28;
      w = textWidth(this.item.label, size, 3);
    }
    drawText(ctx, this.item.label, 240, LABEL_Y, { size, color: k.text, spacing: 3 });
    if (this.item.info) infoGlyph(p, { x: 240 + w / 2 + 20, y: LABEL_Y + 2 }, k.dim);
    if (this.item.status) {
      const s = this.item.status(this.accent);
      drawText(ctx, s.text, 240, STATUS_Y, { size: 20, color: s.color, maxWidth: 360 });
    }
  }
}

export function makeCardChain(name, caption, accent, items) {
  return new WindowChain(name, items.map((it) => new CardWindow(caption, accent, it)));
}

// ---------------------------------------------------------------------------
// Previews
// ---------------------------------------------------------------------------

const off = (c, dx, dy) => ({ x: c.x + dx, y: c.y + dy });

function bezier(a, b, c, d, t) {
  const u = 1 - t;
  return {
    x: u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
    y: u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y,
  };
}

const ROUTE = [
  [{ x: -72, y: 76 }, { x: -54, y: 30 }, { x: -10, y: 56 }, { x: -2, y: 8 }],
  [{ x: -2, y: 8 }, { x: 6, y: -40 }, { x: 40, y: -38 }, { x: 60, y: -56 }],
];

export function route() {
  return (p, c, accent) => {
    for (let gy = -2; gy <= 2; gy++) for (let gx = -2; gx <= 2; gx++) p.disc(off(c, gx * 30, gy * 30 - 10), 2, k.coneBgEdge);
    let carry = 0;
    let prev = ROUTE[0][0];
    for (const seg of ROUTE) {
      for (let i = 1; i <= 40; i++) {
        const q = bezier(...seg, i / 40);
        carry += Math.hypot(q.x - prev.x, q.y - prev.y);
        if (carry >= 9) {
          carry = 0;
          p.disc(off(c, Math.trunc(q.x), Math.trunc(q.y)), 2, accent);
        }
        prev = q;
      }
    }
    const a = bezier(...ROUTE[1], 0.45), b = bezier(...ROUTE[1], 0.5);
    const heading = Math.atan2(b.x - a.x, -(b.y - a.y)) / DEG;
    const tip = off(c, Math.trunc(b.x), Math.trunc(b.y));
    p.triangle(polar(tip, heading, 12), polar(tip, heading + 140, 10), polar(tip, heading - 140, 10), tint(accent));
    p.disc(off(c, -72, 76), 6, k.coneBg, 255, 2, k.dim);
    p.disc(off(c, -2, 8), 5, k.coneBg, 255, 2, accent);
    p.disc(off(c, 60, -56), 9, k.coneBg, 255, 2, palette.title);
    p.disc(off(c, 60, -56), 3, palette.title);
  };
}

// Range cones from the robot's telemetry (placeholders until it sends some),
// with `body` (an image, its front at `anchor`) at their origin.
export function radar(robot, body = null, anchorX = 0, anchorY = 0) {
  return (p, c, accent) => {
    const ANGLES = [0, -45, 45, -90, 90];
    const PLACEHOLDER = [0.82, 0.48, 1.0, 0.36, 0.7];
    const LEN = 100, HALF = 13.5, MAX_MM = 1300;
    const t = robot.telemetry;
    const o = off(c, 0, -8);
    const bg = mix(k.coneBg, accent, 0.12);
    for (let i = 0; i < 5; i++) {
      p.wedge(o, ANGLES[i], HALF, LEN, bg);
      const f = t.has_ranges ? Math.min(t.ranges[i], MAX_MM) / MAX_MM : PLACEHOLDER[i];
      const len = Math.max(6, LEN * f);
      p.wedge(o, ANGLES[i], HALF, len, t.has_ranges ? mix(bg, accent, 0.4) : k.coneBgEdge);
      p.arc(o, len, 3, ANGLES[i] - HALF, ANGLES[i] + HALF, t.has_ranges ? tint(accent) : k.tickMinor);
    }
    if (body) {
      const SCALE = 120;
      const at = off(o, ((body.w / 2 - anchorX) * SCALE) / 256, ((body.h / 2 - anchorY) * SCALE) / 256);
      p.image(body, at, SCALE);
    } else {
      p.disc(o, 6, accent);
    }
  };
}

function tempColor(c) {
  if (c >= 60) return palette.alert;
  if (c >= 50) return palette.warning;
  return palette.good;
}

export function servoRing(robot, count) {
  return (p, c) => {
    const t = robot.telemetry;
    const step = 360 / count;
    for (let i = 0; i < count; i++) {
      const a = i * step;
      const hot = t.has_hottest && t.hottest_id === i + 1;
      p.arc(c, 106, 16, a - step * 0.42, a + step * 0.42, hot ? tempColor(t.hottest_c) : palette.scroll, hot ? 255 : 127);
    }
    p.text(off(c, 0, -10), String(count), 48, k.text);
    p.text(off(c, 0, 30), 'servos', 14, k.dim);
  };
}

// A power symbol (POWER).
export function power() {
  return (p, c, accent) => {
    p.arc(c, 70, 14, 35, 325, accent, 255, true); // open at the top
    p.line(off(c, 0, -84), off(c, 0, -18), tint(accent), 14);
  };
}

export function response() {
  return (p, c, accent) => {
    const X0 = -84, X1 = 84, BASE = 44, UNIT = 72;
    p.line(off(c, X0, BASE), off(c, X1, BASE), k.coneBgEdge, 2);
    p.line(off(c, X0, BASE), off(c, X0, BASE - 96), k.coneBgEdge, 2);
    for (let x = X0; x < X1; x += 12) p.line(off(c, x, BASE - UNIT), off(c, x + 5, BASE - UNIT), k.tickMinor, 2);
    const pts = [off(c, X0, BASE)];
    for (let i = 1; i <= 48; i++) {
      const s = (1.6 * i) / 48;
      const v = 1 - Math.exp(-3 * s) * (Math.cos(8 * s) + 0.375 * Math.sin(8 * s));
      pts.push(off(c, X0 + ((X1 - X0) * i) / 48, BASE - Math.round(v * UNIT)));
    }
    p.polyline(pts, accent, 3);
  };
}

export function gauge() {
  return (p, c, accent) => {
    const A0 = -135, A1 = 135, NEEDLE = -20;
    p.arc(c, 88, 10, A0, A1, k.coneBgEdge, 255, true);
    p.arc(c, 88, 10, A0, NEEDLE, accent, 255, true);
    for (let a = A0; a <= A1 + 0.1; a += 27) p.line(polar(c, a, 64), polar(c, a, 72), k.tickMinor, 2);
    p.line(c, polar(c, NEEDLE, 66), tint(accent), 4);
    p.disc(c, 9, accent);
  };
}

// ---------------------------------------------------------------------------
// Status lines
// ---------------------------------------------------------------------------

// For a robot this URC has no link to. The URC says "no MAC in robots.json";
// here the link goes to one robot only, so the others are just not on it.
export function unlinkedStatus() {
  const link = Link.get();
  if (!link.connected) return { text: 'no link to the robot', color: palette.alert };
  return { text: `not on this link (${link.robotName})`, color: k.dim };
}

export function linkStatus(robot) {
  return (accent) => {
    if (!robot.configured()) return unlinkedStatus();
    const since = robot.msSinceHeard();
    if (since < 0) return { text: 'not heard yet', color: k.dim };
    if (since <= ONLINE_MS) {
      const t = robot.telemetry;
      return { text: t.has_volts ? `online${BULLET}${t.volts.toFixed(1)} V` : `online${BULLET}WiFi`, color: tint(accent) };
    }
    const s = Math.trunc(since / 1000);
    return { text: s < 120 ? `last heard ${s} s ago` : `last heard ${Math.trunc(s / 60)} min ago`, color: k.dim };
  };
}

export function hottestStatus(robot) {
  return () => {
    const t = robot.telemetry;
    if (!t.has_hottest) return { text: 'not ported yet', color: k.dim };
    return { text: `hottest ${t.hottest_c.toFixed(0)}${DEG_SIGN}C${BULLET}servo ${t.hottest_id}`, color: tempColor(t.hottest_c) };
  };
}

export function todoStatus() {
  return () => ({ text: 'not ported yet', color: k.dim });
}

export { Painter };
