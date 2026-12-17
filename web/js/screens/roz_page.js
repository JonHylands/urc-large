// Shared by Roz's SENSORS and SERVOS screens (main/ui/screens/roz_page.h and
// the SensorSession of roz_sensors.cpp): a session that asks Roz to stream
// sensors and servo health while its screens are on the stack, and the page
// base class that refreshes at 10 Hz and says "waiting for Roz..." while
// nothing comes.

import { Window, Navigator } from '../nav.js';
import { k, drawText, lighten, lineHeight, WHITE } from '../draw.js';
import { palette } from '../theme.js';
import { Link } from '../link.js';
import * as backdrop from '../backdrop.js';
import { ROZ } from './roz_draw.js';
import { leaveIfNotOurs } from './control.js';

export const REFRESH_MS = 100; // sensors come at 10 Hz
const FRESH_MS = 1500;
const RESTART_MS = 2000;       // resend SENSORS-START this often while nothing comes
const TRACE_MAX = 400;
export const HISTORY = 100;    // range samples kept: 10 s at 10 Hz
export const SERVO_COUNT = 16; // servo ids 1..16

export function tempColor(c) {
  return c >= 65 ? palette.alert : c >= 50 ? palette.warning : palette.good;
}

export function voltsColor(v) {
  return v < 10.5 ? palette.alert : v < 11.1 ? palette.warning : palette.good;
}

function nums(p, key, n) {
  const a = p[key];
  if (!Array.isArray(a) || a.length < n) return null;
  const out = a.slice(0, n);
  return out.every((v) => typeof v === 'number' && Number.isFinite(v)) ? out : null;
}

// ---------------------------------------------------------------------------
// SensorSession
// ---------------------------------------------------------------------------

export class SensorSession {
  // servosMs: ask for servo packets this often (Roz's default, 500 ms, if 0).
  constructor(robot, servosMs = 0) {
    this.robot = robot;
    this.servosMs = servosMs;
    this.chains = [];
    this.s = {
      has_ranges: false, rng: [0, 0, 0, 0, 0], raw: [0, 0, 0, 0, 0],
      has_imu: false, pitch: 0, roll: 0, yaw: 0,
      has_flow: false, flow_dx: 0, flow_dy: 0,
      has_volts: false, volts: 0, power: '',
      has_button: false, button: false,
      has_pose: false, pose: [0, 0, 0, 0, 0, 0, 0],
      at: 0,
    };
    const z = () => new Array(SERVO_COUNT).fill(0);
    this.servos = { has: false, temp: z(), volts: z(), torque: z().map(() => false), pos: z(), load: z(), has_pos: false, at: 0 };
    this.hist = [0, 1, 2, 3, 4].map(() => new Array(HISTORY).fill(0));
    this.histLen = 0;
    this.histNext = 0;
    this.histCount = 0;
    this.trace = [];
    this.flowX = 0;
    this.flowY = 0;
    this.flowTotal = 0;
    this.stopped = false;

    // Where Roz's menu is: back there if another URC takes control or a mission starts.
    this.menuDepth = Navigator.get().stack.length;
    this.leaving = false;
    this.listener = Link.get().subscribe((r, p) => {
      if (r !== robot) return;
      if ((p.type === 'control' || p.type === 'busy') && !this.leaving) {
        this.leaving = leaveIfNotOurs(robot, this.menuDepth, palette.title);
        return;
      }
      this.onPacket(p);
    });
    this.sendStart();
    this.keepAlive = setInterval(() => {
      if (!this.leaving) this.leaving = leaveIfNotOurs(robot, this.menuDepth, palette.title);
      if (!this.leaving && !this.fresh()) this.sendStart();
    }, RESTART_MS);
    // Stop once none of this session's chains is on the stack (the URC frees
    // the session when its last page goes).
    this.watch = setInterval(() => this.check(), 250);
    Navigator.get().setScreensaverEnabled(false);
    console.log('sensors started');
  }

  // A chain whose pages use this session; the session lives while any is on the stack.
  addChain(chain) {
    this.chains.push(chain);
    return chain;
  }

  check() {
    const stack = Navigator.get().stack;
    if (!this.chains.some((c) => stack.includes(c))) this.stop();
  }

  stop() {
    if (this.stopped) return;
    this.stopped = true;
    clearInterval(this.keepAlive);
    clearInterval(this.watch);
    Link.get().unsubscribe(this.listener);
    this.robot.sendType('SENSORS-STOP');
    Navigator.get().setScreensaverEnabled(true);
    console.log('sensors stopped');
  }

  sendStart() {
    this.robot.sendType('SENSORS-START', this.servosMs ? { servos_ms: this.servosMs } : {});
  }

  fresh() { return this.s.at > 0 && performance.now() - this.s.at < FRESH_MS; }

  onPacket(p) {
    const s = this.s;
    if (p.type === 'shutdown') { // Roz's answer to the POWER screen's SHUTDOWN
      this.shutdown = { seconds: typeof p.s === 'number' ? p.s : 20, at: performance.now() };
      return;
    }
    if (p.type === 'sensors') {
      let v;
      if ((v = nums(p, 'rng', 5))) {
        s.has_ranges = true;
        s.rng = v;
        for (let i = 0; i < 5; i++) this.hist[i][this.histNext] = v[i];
        this.histNext = (this.histNext + 1) % HISTORY;
        this.histLen = Math.min(this.histLen + 1, HISTORY);
        this.histCount++;
        s.raw = nums(p, 'raw', 5) || v.slice();
      }
      if ((v = nums(p, 'imu', 3))) {
        s.has_imu = true;
        [s.pitch, s.roll, s.yaw] = v;
      }
      if ((v = nums(p, 'flow', 2))) {
        s.has_flow = true;
        [s.flow_dx, s.flow_dy] = v;
        this.flowX += v[0];
        this.flowY += v[1];
        this.flowTotal += Math.hypot(v[0], v[1]);
        const last = this.trace[this.trace.length - 1];
        if (!last || Math.hypot(this.flowX - last.x, this.flowY - last.y) >= 2) {
          this.trace.push({ x: this.flowX, y: this.flowY });
          if (this.trace.length > TRACE_MAX) this.trace.splice(0, TRACE_MAX / 4);
        }
      }
      if ((v = nums(p, 'pose', 7))) {
        s.has_pose = true;
        s.pose = v.map(Math.round);
      }
      if (typeof p.rv === 'number') {
        s.has_volts = true;
        s.volts = p.rv;
      }
      if (typeof p.ps === 'string') s.power = p.ps;
      if (typeof p.btn === 'number' || typeof p.btn === 'boolean') {
        s.has_button = true;
        s.button = !!p.btn;
      }
      s.at = performance.now();
    } else if (p.type === 'servos') {
      const sv = this.servos;
      const n = SERVO_COUNT;
      let v;
      if ((v = nums(p, 't', n))) {
        sv.has = true;
        sv.temp = v.map(Math.round);
      }
      if ((v = nums(p, 'v', n))) sv.volts = v.map((x) => x / 10);
      if ((v = nums(p, 'q', n))) sv.torque = v.map((x) => x !== 0);
      if ((v = nums(p, 'p', n))) {
        sv.has_pos = true;
        sv.pos = v.map(Math.round);
        const l = nums(p, 'l', n);
        if (l) sv.load = l.map(Math.round);
      }
      sv.at = performance.now();
    }
  }

  // Averaged range history for sensor i (F, FL, FR, L, R), oldest first.
  history(i) {
    const out = [];
    for (let j = 0; j < this.histLen; j++) out.push(this.hist[i][(this.histNext - this.histLen + j + HISTORY) % HISTORY]);
    return out;
  }

  clearFlow() {
    this.trace = [];
    this.flowX = this.flowY = this.flowTotal = 0;
  }

  anyTorque() { return this.servos.torque.some((on) => on); }

  // All servos' torque (id omitted), or one servo's (id 1..16).
  setTorque(on, id = 0) {
    if (id) {
      if (id < 1 || id > SERVO_COUNT) return;
      this.robot.sendType('TORQUE', { id, on });
      this.servos.torque[id - 1] = on;
    } else {
      this.robot.sendType('TORQUE', { on });
      this.servos.torque.fill(on);
    }
  }
}

// ---------------------------------------------------------------------------
// Widgets (make_title, make_note, make_button)
// ---------------------------------------------------------------------------

export function drawTitle(ctx, text, y = 36) {
  drawText(ctx, text, 240, y, { size: 20, color: palette.title, valign: 'top', spacing: 2 });
}

export function drawNote(ctx, text, y) {
  drawText(ctx, text, 240, y, { size: 14, color: k.dim, valign: 'top' });
}

// A rounded button, centred on x 240 with its top at y. Add its hit with
// page.addButton(); draw it with page.drawButton().
export function buttonRect(w, h, y) { return [240 - w / 2, y, w, h]; }

// ---------------------------------------------------------------------------
// SensorPage
// ---------------------------------------------------------------------------

export class SensorPage extends Window {
  constructor(name, session) {
    super(name);
    this.session = session;
  }

  get s() { return this.session.s; }

  onActivate() {
    this.refresh();
    this.every(REFRESH_MS, () => this.refresh());
  }

  // Subclasses: buildPage() (add hits), paintPage(p), refreshPage() (optional, 10 Hz).
  buildPage() {}
  paintPage() {}
  refreshPage() {}
  // Where the "waiting for Roz..." note goes, or false for none.
  waitingY() { return 62; }

  build() { this.buildPage(); }

  refresh() { if (this.built) this.refreshPage(); }

  paint(p) {
    backdrop.paint(p.ctx, ROZ);
    this.paintPage(p);
    if (!this.session.fresh() && this.waitingY() !== false) {
      drawText(p.ctx, 'waiting for Roz...', 240, this.waitingY(), { size: 14, color: palette.warning, valign: 'top' });
    }
  }

  // A rounded button (rozpage::make_button): text, size, top y; onTap; enabled() optional.
  addButton(rect, onTap, enabled) {
    return this.addHit({ rect, onTap, enabled });
  }

  drawButton(p, hit, label) {
    const [x, y, w, h] = hit.rect;
    const disabled = hit.enabled && !hit.enabled();
    const pressed = this.isPressed(hit);
    const fill = disabled ? k.coneBgEdge : pressed ? lighten(palette.button, 40) : palette.button;
    p.rect(x, y, w, h, { fill, radius: 12 });
    drawText(p.ctx, label, x + w / 2, y + h / 2, { size: 20, color: disabled ? palette.button : WHITE });
  }
}

export { lineHeight };
