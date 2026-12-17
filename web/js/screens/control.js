// Which URC controls a robot: the web side of main/ui/control_overlay.cpp.
//
// Only the URC in control can use Roz's menu (missions, SENSORS, SERVOS,
// POWER). Another URC sees who has control and can ask for it; the
// controller is asked ALLOW / NO over whatever it's showing. The screens for
// between missions also close if a mission is running.

import { Navigator } from '../nav.js';
import { k, mix, tint, drawText, lineHeight, lighten, WHITE, CENTER } from '../draw.js';
import { palette } from '../theme.js';
import { wrapLines, infoOverlay } from './info.js';

const PANEL_W = 364, PAD_H = 26, PAD_V = 22, ROW = 14, BTN_H = 44, GAP = 16;

// A panel like info.js's, with buttons [{label, w, enabled(), onTap()}] instead of
// "TAP TO CLOSE". text() is read at each paint. A tap off the buttons does nothing.
function panelOverlay(title, text, buttons, accent) {
  let rects = [];
  let pressed = null;
  const o = {
    paint(p) {
      p.rect(0, 0, 480, 480, { fill: palette.background, opa: 204 });
      const inner = PANEL_W - 2 * PAD_H;
      const headH = lineHeight(28), bodyLH = lineHeight(20) + 4;
      const lines = wrapLines(text(), 20, inner).slice(0, 4);
      const bodyH = lines.length * bodyLH - 4;
      const h = 2 * PAD_V + headH + bodyH + BTN_H + 2 * ROW;
      const x = CENTER - PANEL_W / 2, y = CENTER - h / 2;
      p.rect(x, y, PANEL_W, h, { fill: mix(k.coneBg, accent, 0.14), radius: 32, border: 3, borderCol: accent });
      let cy = y + PAD_V;
      drawText(p.ctx, title, CENTER, cy, { size: 28, color: tint(accent), valign: 'top', maxWidth: inner });
      cy += headH + ROW;
      drawText(p.ctx, lines.join('\n'), CENTER, cy, { size: 20, color: k.text, valign: 'top', lineSpace: 4 });
      cy += bodyH + ROW;
      const total = buttons.reduce((a, b) => a + b.w, 0) + GAP * (buttons.length - 1);
      let bx = CENTER - total / 2;
      rects = buttons.map((b) => {
        const r = [bx, cy, b.w, BTN_H];
        const disabled = b.enabled && !b.enabled();
        const fill = disabled ? k.coneBgEdge : pressed === b ? lighten(palette.button, 40) : palette.button;
        p.rect(r[0], r[1], r[2], r[3], { fill, radius: 12 });
        drawText(p.ctx, b.label, r[0] + r[2] / 2, r[1] + r[3] / 2, { size: 20, color: disabled ? palette.button : WHITE });
        bx += b.w + GAP;
        return { b, r };
      });
    },
    tap(pt) {
      for (const { b, r } of rects) {
        if (pt.x >= r[0] && pt.x < r[0] + r[2] && pt.y >= r[1] && pt.y < r[1] + r[3]) {
          if (b.enabled && !b.enabled()) return false;
          return b.onTap() !== false;
        }
      }
      return false;
    },
  };
  return o;
}

function missionText(robot) {
  return `${robot.name} is running ${robot.busyMission || 'a mission'}.`;
}

// Wrap a menu action: it runs only if this URC may use the robot now. Otherwise a
// panel says why, with TAKE CONTROL; the action runs once control comes.
export function controlGate(robot, accent, action) {
  return () => {
    const nav = Navigator.get();
    const w = nav.current();
    if (robot.control() === 'other') {
      let asked = false, refusals = robot.controlRefusals, timer = 0;
      const by = () => robot.controllerName || 'another URC';
      const o = panelOverlay(robot.name, () => {
        if (robot.controlRefusals !== refusals) return `${by()} said no.`;
        if (asked || robot.controlAsked) return `Asking ${by()}...`;
        return `${by()} has control of ${robot.name}.`;
      }, [
        { label: 'TAKE CONTROL', w: 186, enabled: () => !(asked || robot.controlAsked) || robot.controlRefusals !== refusals,
          onTap: () => { robot.requestControl(); refusals = robot.controlRefusals; asked = true; w.invalidate(); return false; } },
        { label: 'CLOSE', w: 106, onTap: () => true },
      ], accent);
      o.onClose = () => clearInterval(timer);
      timer = setInterval(() => {
        if (robot.controlRefusals !== refusals) asked = false;
        if (robot.control() !== 'other') {
          w.closeOverlay();
          if (asked && robot.control() === 'mine') action();
          return;
        }
        w.invalidate();
      }, 250);
      w.openOverlay(o);
    } else if (robot.inMission()) {
      w.openOverlay(infoOverlay('MISSION RUNNING', missionText(robot) + ' End it first.', accent));
    } else {
      action();
    }
  };
}

// Ask ALLOW / NO, over any screen, when another URC asks for control. No answer in 30 s is a no.
export function watchControlRequests(robot, accent) {
  let seen = robot.controlRequests, open = null, openedAt = 0;
  const answer = (allow) => {
    console.log(`${allow ? 'handing' : 'keeping'} control (${robot.requesterName})`);
    robot.answerControl(allow);
    const w = open?.w;
    open = null;
    if (w && w.overlay) w.closeOverlay();
    return true;
  };
  setInterval(() => {
    const w = Navigator.get().current();
    if (robot.controlRequests !== seen) {
      seen = robot.controlRequests;
      openedAt = performance.now();
      if (!open) {
        open = { o: panelOverlay('CONTROL', () => `${robot.requesterName} wants to control ${robot.name}.`, [
          { label: 'ALLOW', w: 140, onTap: () => answer(true) },
          { label: 'NO', w: 140, onTap: () => answer(false) },
        ], accent) };
      }
    }
    if (!open || !w) return;
    if (performance.now() - openedAt > 30000) { answer(false); return; }
    // Keep it showing on whatever window is current (moving closes overlays).
    if (w.overlay !== open.o) { open.w = w; w.openOverlay(open.o); }
  }, 250);
}

// For a screen meant for between missions, opened at depth `depth`: if this URC has
// lost control or a mission is running, go back to that depth and say why.
export function leaveIfNotOurs(robot, depth, accent) {
  let why;
  if (robot.control() === 'other') why = `${robot.controllerName || 'Another URC'} has control of ${robot.name} now.`;
  else if (robot.inMission()) why = missionText(robot);
  else return false;
  console.log(`leaving ${robot.name}'s screens: ${why}`);
  setTimeout(() => {
    const nav = Navigator.get();
    if (nav.stack.length > depth) {
      nav.popTo(depth);
      nav.current()?.openOverlay(infoOverlay(robot.name, why, accent));
    }
  }, 0);
  return true;
}
