// The "calibrate" run screen (main/ui/screens/calibrate_run.cpp): two pages
// in a chain.
//
//   Instructions   the robot's steps, numbered, and START (sends
//                  MISSION-STARTED, then moves on to the feedback page).
//   Feedback       a progress ring, the quality (0..3, as the BNO085 reports
//                  its accuracy), the robot's message, and CANCEL / SAVE.
//                  SAVE sends CALIBRATE-SAVE, and is enabled once the robot
//                  says it's ready; the robot answers "saved".
//
// The robot reports with {"type":"calib", p, q, msg, ready, saved}. Leaving
// the chain (swipe up and hold, or CANCEL) sends MISSION-ENDED, if started.

import { Window, WindowChain, Navigator } from '../nav.js';
import { k, mix, drawText } from '../draw.js';
import { palette } from '../theme.js';
import * as backdrop from '../backdrop.js';
import { registerRunScreen } from './missions.js';
import { wrapLines } from './info.js';

const REFRESH_MS = 200;
const END_HOLD_MS = 1000;

const RING_C = { x: 240, y: 196 };
const RING_R = 84;
const RING_W = 14;
const BUTTON_Y = 368;

// What the two pages share: the mission, and whether it has been started.
class CalibSession {
  constructor(robot, category, mission, accent) {
    this.robot = robot;
    this.category = category;
    this.mission = mission;
    this.accent = accent;
    this.started = false;
    this.closed = false;
    this.chain = null;
    robot.resetCalib();
    Navigator.get().setScreensaverEnabled(false);
  }

  start() {
    if (this.started) return;
    this.robot.resetCalib();
    this.started = this.robot.sendType('MISSION-STARTED', { mission_name: this.mission.name, cat: this.category });
    if (!this.started) console.warn('calib: MISSION-STARTED not sent');
  }

  save() { this.robot.sendType('CALIBRATE-SAVE'); }

  caption() { return `${this.robot.name} ${this.category}`.toUpperCase(); }

  // A page let go: if the chain is no longer showing, it was popped (the URC's
  // session destructor).
  maybeClose() {
    if (this.closed) return;
    const nav = Navigator.get();
    if (nav.stack.includes(this.chain)) return;
    this.closed = true;
    if (this.started) this.robot.sendType('MISSION-ENDED');
    nav.setScreensaverEnabled(true);
    console.log(`calib: ${this.robot.name}: '${this.mission.name}' closed${this.started ? '' : ' (never started)'}`);
  }
}

// A rounded button, `w` wide and 60 high, centred on c.
function paintButton(p, c, w, text, accent, { pressed = false, enabled = true } = {}) {
  p.rect(c.x - w / 2, c.y - 30, w, 60, {
    fill: pressed && enabled ? mix(k.coneBg, accent, 0.35) : k.coneBg,
    radius: 30, border: 3, borderCol: enabled ? accent : palette.panel_edge,
  });
  drawText(p.ctx, text, c.x, c.y, { size: 20, color: enabled ? k.text : k.dim, spacing: 3 });
}

function buttonRect(c, w) { return [c.x - w / 2, c.y - 30, w, 60]; }

class CalibPage extends Window {
  constructor(name, session) {
    super(name);
    this.session = session;
  }

  popHoldMs() { return END_HOLD_MS; }
  popHoldHint() { return 'hold to leave calibration'; }

  onDeactivate() { this.session.maybeClose(); }

  paintHeader(p, titleSize, titleY) {
    const ctx = p.ctx;
    backdrop.paint(ctx, this.session.accent);
    drawText(ctx, this.session.caption(), 240, 48, { size: 14, color: k.dim, spacing: 4 });
    drawText(ctx, this.session.mission.name, 240, titleY, { size: titleSize, color: palette.title, maxWidth: 340 });
  }
}

// ---- instructions ----

class InstructionsPage extends CalibPage {
  build() {
    const m = this.session.mission;
    if (!m.steps.length) {
      this.text = m.desc || 'Press START, then follow the robot.';
      this.centred = true;
    } else {
      this.text = m.steps.map((s, i) => `${i + 1}.  ${s}`).join('\n');
      this.centred = false;
    }
    // Wrapped to 340 px, at most 196 px high (y 136..332: above the button).
    const lh = 22 + 6;
    this.lines = wrapLines(this.text, 20, 340).slice(0, Math.max(1, Math.floor((196 + 6) / lh)));
    this.startHit = this.addHit({
      rect: buttonRect({ x: 240, y: BUTTON_Y }, 200),
      onTap: () => {
        this.session.start();
        this.nav.next(); // the feedback page
      },
    });
  }

  paint(p) {
    this.paintHeader(p, 40, 98);
    const ctx = p.ctx;
    drawText(ctx, this.lines.join('\n'), this.centred ? 240 : 70, 136, {
      size: 20, color: k.text, valign: 'top', align: this.centred ? 'center' : 'left', lineSpace: 6,
    });
    paintButton(p, { x: 240, y: BUTTON_Y }, 200, this.session.started ? 'NEXT' : 'START', this.session.accent,
      { pressed: this.isPressed(this.startHit) });
  }
}

// ---- feedback ----

const QUALITY = ['UNRELIABLE', 'LOW', 'MEDIUM', 'HIGH'];

class FeedbackPage extends CalibPage {
  constructor(name, session) {
    super(name, session);
    this.saveSent = false;
  }

  saveEnabled() {
    const c = this.session.robot.calib;
    return !this.session.started || (c.ready && !c.saved);
  }

  build() {
    this.cancelHit = this.addHit({
      rect: buttonRect({ x: 163, y: BUTTON_Y }, 140),
      onTap: () => this.nav.pop(),
    });
    this.saveHit = this.addHit({
      rect: buttonRect({ x: 317, y: BUTTON_Y }, 140),
      enabled: () => this.saveEnabled(),
      onTap: () => {
        if (!this.session.started) {
          this.session.start();
        } else {
          this.session.save();
          this.saveSent = true;
        }
        this.invalidate();
      },
    });
  }

  onActivate() { this.every(REFRESH_MS, () => {}); }

  paint(p) {
    const ctx = p.ctx;
    const s = this.session;
    const c = s.robot.calib;
    const started = s.started;
    this.paintHeader(p, 28, 92);

    const progress = started && c.active ? Math.max(0, Math.min(100, c.progress)) : 0;
    p.ring(RING_C, RING_R, RING_W, k.coneBg);
    const col = c.saved ? palette.good : s.accent;
    if (progress >= 100) p.ring(RING_C, RING_R, RING_W, col);
    else if (progress > 0) p.arc(RING_C, RING_R, RING_W, 0, (360 * progress) / 100, col, 255, true);

    drawText(ctx, started ? `${progress}%` : '--', RING_C.x, RING_C.y - 8, { size: 40, color: k.text });

    let quality = '', qcol = k.dim;
    if (started && c.active && c.quality >= 0) {
      const q = Math.min(3, c.quality);
      quality = QUALITY[q];
      qcol = q >= 3 ? palette.good : q >= 2 ? palette.warning : palette.alert;
    } else if (started) {
      quality = 'WAITING';
    }
    if (quality) drawText(ctx, quality, RING_C.x, RING_C.y + 30, { size: 14, color: qcol, spacing: 2 });

    let msg, msgCol = k.text;
    if (!started) {
      msg = 'Not started: press START.';
      msgCol = k.dim;
    } else if (c.saved) {
      msg = 'Saved.';
      msgCol = palette.good;
    } else if (!c.active) {
      msg = s.robot.online(3000) ? 'Waiting for the robot...' : 'No word from the robot.';
      msgCol = k.dim;
    } else {
      msg = c.msg || '';
    }
    if (msg) {
      const lines = wrapLines(msg, 20, 330).slice(0, 2); // two lines
      drawText(ctx, lines.join('\n'), 240, 292, { size: 20, color: msgCol, valign: 'top' });
    }

    paintButton(p, { x: 163, y: BUTTON_Y }, 140, 'CANCEL', palette.alert, { pressed: this.isPressed(this.cancelHit) });
    const label = !started ? 'START' : c.saved ? 'SAVED' : this.saveSent ? 'SAVING' : 'SAVE';
    paintButton(p, { x: 317, y: BUTTON_Y }, 140, label, s.accent,
      { pressed: this.isPressed(this.saveHit), enabled: this.saveEnabled() });
  }
}

registerRunScreen('calibrate', (robot, category, mission, accent) => {
  const session = new CalibSession(robot, category, mission, accent);
  session.chain = new WindowChain(`${mission.name} calibration`, [
    new InstructionsPage(mission.name, session),
    new FeedbackPage(`${mission.name} feedback`, session),
  ]);
  return session.chain;
});
