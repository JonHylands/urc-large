// The web URC: URC-LARGE's screens on a phone or tablet, linked straight to
// the robot's computer (see link.js). The canvas is the URC's round 480 x 480
// display, scaled to fit the browser.
//
// URL options (for testing):
//   ?server=http://host:8080   link to a robot server other than this page's
//   ?script=STEPS              run touch steps after loading, then stop
//                              (headless screenshots: see web/README.md)
//   ?theme=modern_light        start with this theme

import { SIZE, CENTER, css, drawText } from './draw.js';
import { loadThemes, palette, themeCount, theme, setTheme } from './theme.js';
import { Navigator, WindowChain } from './nav.js';
import { Link } from './link.js';
import { sidePane, onSidePaneChange } from './layout.js';
import { AdminWindow, ThemeWindow, DiagnosticsWindow } from './screens/admin.js';
import { buildRobotChain } from './screens/robots.js';
import './screens/roz_run.js';
import './screens/calibrate_run.js';
import { camera } from './camera.js';

const params = new URLSearchParams(location.search);
const canvas = document.getElementById('screen');
const ctx = canvas.getContext('2d');
const nav = Navigator.get();
let scale = 1;

// The canvas covers the whole window, so touches around the circle count too
// (a swipe up may start below it). The circle sits in the middle, just inside
// the window's shorter side, with a faint ring around it to show its edge.
// With a side pane (the camera, during a run), the window splits along its
// longer side: the circle in the first half (top or left), the pane, a square,
// in the other.
const MARGIN_CSS = 10;
let originX = 0, originY = 0; // the circle's box in canvas pixels
function fit() {
  const w = window.innerWidth, h = window.innerHeight;
  const dpr = window.devicePixelRatio || 1;
  canvas.style.width = w + 'px';
  canvas.style.height = h + 'px';
  canvas.width = Math.round(w * dpr);
  canvas.height = Math.round(h * dpr);
  // The circle's region, in CSS pixels.
  let rx = 0, ry = 0, rw = w, rh = h;
  const pane = sidePane();
  if (pane) {
    const portrait = h >= w;
    if (portrait) rh = h / 2; else rw = w / 2;
    const px = portrait ? 0 : w / 2, py = portrait ? h / 2 : 0;
    const size = Math.max(100, Math.floor(Math.min(rw, rh)) - 2 * MARGIN_CSS);
    Object.assign(pane.style, {
      left: `${px + (rw - size) / 2}px`, top: `${py + (rh - size) / 2}px`, width: `${size}px`, height: `${size}px`,
    });
  }
  const css = Math.max(100, Math.floor(Math.min(rw, rh)) - 2 * MARGIN_CSS);
  scale = (css * dpr) / SIZE;
  originX = (rx + (rw - css) / 2) * dpr;
  originY = (ry + (rh - css) / 2) * dpr;
  nav.invalidate();
}
onSidePaneChange(fit);

// The page's errors: shown on the screen for a while, and sent to the robot's log.
let lastError = null; // {text, at}
function reportError(text) {
  lastError = { text: String(text), at: performance.now() };
  nav.invalidate();
}

// Everything the page logs goes to the robot's log too (navigation, the link,
// errors), so a phone's session can be followed there.
for (const level of ['log', 'warn', 'error']) {
  const original = console[level].bind(console);
  let sent = 0, second = 0;
  console[level] = (...args) => {
    original(...args);
    const now = Math.floor(performance.now() / 1000);
    if (now !== second) { second = now; sent = 0; }
    if (++sent > 20) return;
    const text = args.map((a) => (a instanceof Error ? a.stack || a.message : typeof a === 'string' ? a : JSON.stringify(a))).join(' ');
    Link.get().report(`${level}: ${text}`);
    if (level === 'error') reportError(text);
  };
}
window.addEventListener('error', (e) => console.error(`${e.message} (${(e.filename || '').split('/').pop()}:${e.lineno})`));
window.addEventListener('unhandledrejection', (e) => console.error(`unhandled: ${e.reason?.stack || e.reason}`));

function frame(now) {
  try {
    if (nav.dirty || nav.animating() || lastError) {
      ctx.setTransform(1, 0, 0, 1, 0, 0);
      ctx.fillStyle = '#000';
      ctx.fillRect(0, 0, canvas.width, canvas.height);
      ctx.setTransform(scale, 0, 0, scale, originX, originY);
      // The edge of the URC's screen.
      ctx.beginPath();
      ctx.arc(CENTER, CENTER, SIZE / 2 + 4, 0, 2 * Math.PI);
      ctx.lineWidth = 2.5;
      ctx.strokeStyle = 'rgba(190, 190, 190, 0.55)';
      ctx.stroke();
      ctx.save();
      ctx.beginPath();
      ctx.arc(CENTER, CENTER, SIZE / 2, 0, 2 * Math.PI);
      ctx.clip();
      try {
        nav.paint(ctx, now);
      } finally {
        if (lastError) {
          if (now - lastError.at > 15000) lastError = null;
          else drawText(ctx, lastError.text, CENTER, 440, { size: 14, color: palette.alert, maxWidth: 300 });
        }
        ctx.restore();
      }
    }
  } catch (err) {
    console.error(err);
  } finally {
    // An error in one window's painting mustn't stop the screen.
    requestAnimationFrame(frame);
  }
}

// ---- touch ----

function toScreen(e) {
  const r = canvas.getBoundingClientRect();
  const px = canvas.width / r.width; // canvas pixels per CSS pixel
  return { x: ((e.clientX - r.left) * px - originX) / scale, y: ((e.clientY - r.top) * px - originY) / scale };
}

let pointer = null; // only one finger at a time, as on the URC
canvas.addEventListener('pointerdown', (e) => {
  if (pointer !== null) return;
  pointer = e.pointerId;
  try { canvas.setPointerCapture(e.pointerId); } catch { /* not supported */ }
  e.preventDefault();
  nav.pointerDown(toScreen(e));
});
canvas.addEventListener('pointermove', (e) => {
  if (e.pointerId !== pointer) return;
  nav.pointerMove(toScreen(e));
});
canvas.addEventListener('pointerup', (e) => {
  if (e.pointerId !== pointer) return;
  pointer = null;
  nav.pointerUp(toScreen(e));  // (an error here still freed the pointer above)
});
// A touch the browser takes away without an up or a cancel must not block the next one.
canvas.addEventListener('lostpointercapture', (e) => {
  if (e.pointerId !== pointer) return;
  pointer = null;
  nav.pointerCancel();
});
canvas.addEventListener('pointercancel', (e) => {
  if (e.pointerId !== pointer) return;
  pointer = null;
  nav.pointerCancel();
});
document.addEventListener('contextmenu', (e) => e.preventDefault());

// ---- test scripts: ?script=tap:240,200;wait:500;swipe:right ----

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function gesture(points, stepMs = 16) {
  nav.pointerDown(points[0]);
  for (const pt of points.slice(1)) {
    await sleep(stepMs);
    nav.pointerMove(pt);
  }
}

function line(a, b, n = 8) {
  return Array.from({ length: n + 1 }, (_, i) => ({ x: a.x + ((b.x - a.x) * i) / n, y: a.y + ((b.y - a.y) * i) / n }));
}

export async function runScript(script) {
  for (const step of script.split(';').map((s) => s.trim()).filter(Boolean)) {
    const [cmd, arg = ''] = step.split(':');
    const nums = arg.split(',').map(Number);
    switch (cmd) {
      case 'wait': await sleep(nums[0] || 0); break;
      case 'tap': nav.pointerDown({ x: nums[0], y: nums[1] }); await sleep(60); nav.pointerUp({ x: nums[0], y: nums[1] }); break;
      case 'down': nav.pointerDown({ x: nums[0], y: nums[1] }); break;
      case 'move': nav.pointerMove({ x: nums[0], y: nums[1] }); break;
      case 'up': nav.pointerUp({ x: nums[0], y: nums[1] }); break;
      case 'swipe': {
        // swipe:right = next (from the right edge), swipe:left = previous, swipe:up = back
        const pts = {
          right: line({ x: 460, y: 240 }, { x: 300, y: 240 }),
          left: line({ x: 20, y: 240 }, { x: 180, y: 240 }),
          up: line({ x: 240, y: 470 }, { x: 240, y: 330 }),
        }[arg];
        if (!pts) break;
        await gesture(pts);
        nav.pointerUp(pts[pts.length - 1]);
        break;
      }
      case 'hold': { // swipe up and hold for the given ms
        const pts = line({ x: 240, y: 470 }, { x: 240, y: 330 });
        await gesture(pts);
        await sleep(nums[0] || 1200);
        nav.pointerUp(pts[pts.length - 1]);
        break;
      }
      case 'rx': { // rx:{"rv":11.8} (URL-encoded), as if the robot had sent it
        Link.get().inject(Link.get().robotName || params.get('robot') || 'ROZ', JSON.parse(decodeURIComponent(step.slice(3))));
        break;
      }
      default: console.warn('script: unknown step', step);
    }
    nav.invalidate();
  }
  document.title += ' (script done)';
}

// ---- start ----

async function start() {
  await Promise.all([loadThemes(), document.fonts.load('20px Montserrat').catch(() => {})]);
  const wanted = params.get('theme');
  if (wanted) for (let i = 0; i < themeCount(); i++) if (theme(i).id === wanted) setTheme(i);
  document.body.style.background = css(0x000000);

  const robots = buildRobotChain();
  const admin = new WindowChain('admin', [new AdminWindow(robots), new ThemeWindow(), new DiagnosticsWindow()]);
  nav.push(admin);

  const link = Link.get();
  link.onState = () => nav.invalidate();
  link.subscribe(() => nav.invalidate());
  link.start(params.get('server') || '');
  console.log(`web URC opened: ${navigator.userAgent}, ${window.innerWidth}x${window.innerHeight} x${window.devicePixelRatio}`);

  fit();
  window.addEventListener('resize', fit);
  requestAnimationFrame(frame);

  window.urc = { nav, link, runScript, palette, camera };
  if (params.get('script')) {
    await sleep(300);
    runScript(params.get('script'));
  }
}

start();
