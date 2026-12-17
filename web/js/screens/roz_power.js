// Roz's POWER screen (main/ui/screens/roz_power.cpp): the servo bus voltage
// and power source, and a button that shuts Roz's Pi down cleanly.
//
// The button asks twice: the first tap arms it for a few seconds, a second
// sends {"type":"SHUTDOWN"}. Roz ends any mission (lying down), turns torque
// off, answers {"type":"shutdown","s":N} and halts; the page then counts the
// N seconds down to "safe to switch off".

import { WindowChain } from '../nav.js';
import { k, drawText, lighten, WHITE } from '../draw.js';
import { palette } from '../theme.js';
import { wrapLines } from './info.js';
import { SensorSession, SensorPage, voltsColor, drawTitle, drawNote, buttonRect } from './roz_page.js';

const ARMED_MS = 4000;  // the second tap must come within this
const ANSWER_MS = 5000; // Roz should answer SHUTDOWN within this

class PowerOffPage extends SensorPage {
  constructor(name, session) {
    super(name, session);
    this.state = 'idle'; // idle, armed, asked, halting, off, noAnswer
  }

  buildPage() {
    this.button = this.addButton(buttonRect(236, 56, 254), () => this.tapped(), () => this.enabled());
  }

  tapped() {
    const now = performance.now();
    if (this.state === 'armed') {
      console.log('asking Roz to shut down');
      this.session.robot.sendType('SHUTDOWN');
      this.state = 'asked';
      this.askedAt = now;
    } else if (this.state === 'idle' || this.state === 'noAnswer') {
      this.state = 'armed';
      this.armedAt = now;
    }
    this.invalidate();
  }

  // Once Roz has answered, its silence is expected: no "waiting for Roz...".
  waitingY() { return this.state === 'halting' || this.state === 'off' ? false : 62; }

  enabled() {
    if (this.state === 'asked' || this.state === 'halting' || this.state === 'off') return false;
    return this.session.fresh();
  }

  refreshPage() {
    const now = performance.now();
    const sd = this.session.shutdown;
    if (sd && (this.state === 'asked' || this.state === 'noAnswer')) {
      console.log(`Roz is shutting down (${sd.seconds} s)`);
      this.state = 'halting';
    }
    if (this.state === 'armed' && now - this.armedAt > ARMED_MS) this.state = 'idle';
    if (this.state === 'asked' && now - this.askedAt > ANSWER_MS) this.state = 'noAnswer';
    if (this.state === 'halting' && now - sd.at >= sd.seconds * 1000) this.state = 'off';
    this.invalidate();
  }

  paintPage(p) {
    const ctx = p.ctx;
    const s = this.s;
    drawTitle(ctx, 'POWER');
    drawNote(ctx, 'SERVO BUS', 100);
    drawText(ctx, s.has_volts ? `${s.volts.toFixed(1)} V` : '--', 240, 120,
      { size: 48, color: s.has_volts && this.session.fresh() ? voltsColor(s.volts) : k.dim, valign: 'top' });
    if (s.power) drawText(ctx, s.power, 240, 180, { size: 20, color: k.dim, valign: 'top' });

    let label = 'SHUT DOWN';
    let note = "Turns Roz's computer off. Roz ends any mission and lies down first.";
    let noteColor = k.dim;
    switch (this.state) {
      case 'idle':
        if (!this.session.fresh()) note = "Roz isn't answering";
        break;
      case 'armed':
        label = 'TAP TO CONFIRM';
        note = "Tap again to shut Roz's Pi down";
        noteColor = palette.warning;
        break;
      case 'asked':
        label = 'SHUTTING DOWN';
        note = 'Asking Roz...';
        break;
      case 'halting': {
        const sd = this.session.shutdown;
        const left = Math.max(0, Math.ceil((sd.seconds * 1000 - (performance.now() - sd.at)) / 1000));
        label = 'SHUTTING DOWN';
        note = `The Pi is halting: safe to switch off in ${left} s`;
        noteColor = palette.warning;
        break;
      }
      case 'off':
        label = 'PI IS OFF';
        note = "Safe to switch Roz's power off";
        noteColor = palette.good;
        break;
      case 'noAnswer':
        note = 'No answer from Roz: it may not have heard';
        noteColor = palette.alert;
        break;
    }
    const [x, y, w, h] = this.button.rect;
    if (this.state === 'armed') {
      const fill = this.isPressed(this.button) ? lighten(palette.alert, 40) : palette.alert;
      p.rect(x, y, w, h, { fill, radius: 12 });
      drawText(ctx, label, x + w / 2, y + h / 2, { size: 20, color: WHITE });
    } else {
      this.drawButton(p, this.button, label);
    }
    wrapLines(note, 14, 300).forEach((line, i) => {
      drawText(ctx, line, 240, 330 + i * 18, { size: 14, color: noteColor, valign: 'top' });
    });
  }
}

export function makeRozPower(robot) {
  const session = new SensorSession(robot);
  return session.addChain(new WindowChain('ROZ power', [new PowerOffPage('Power', session)]));
}
