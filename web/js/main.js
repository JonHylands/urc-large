// The web URC: URC-LARGE's screens on a phone or tablet, linked straight to
// the robot's computer (see link.js). The canvas is the URC's round 480 x 480
// display, scaled to fit the browser.
//
// URL options (for testing):
//   ?server=http://host:8080   link to a robot server other than this page's
//   ?script=STEPS              run touch steps after loading, then stop
//                              (headless screenshots: see web/README.md)
//   ?theme=modern_light        start with this theme

import { SIZE, CENTER, css } from './draw.js';
import { loadThemes, palette, themeCount, theme, setTheme } from './theme.js';
import { Navigator, WindowChain } from './nav.js';
import { Link } from './link.js';
import { AdminWindow, ThemeWindow, DiagnosticsWindow } from './screens/admin.js';
import { buildRobotChain } from './screens/robots.js';
import './screens/roz_run.js';
import './screens/calibrate_run.js';

const params = new URLSearchParams(location.search);
const canvas = document.getElementById('screen');
const ctx = canvas.getContext('2d');
const nav = Navigator.get();
let scale = 1;

function fit() {
  const css = Math.floor(Math.min(window.innerWidth, window.innerHeight));
  const dpr = window.devicePixelRatio || 1;
  canvas.style.width = canvas.style.height = css + 'px';
  canvas.width = canvas.height = Math.round(css * dpr);
  scale = canvas.width / SIZE;
  nav.invalidate();
}

function frame(now) {
  if (nav.dirty || nav.animating()) {
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.fillStyle = '#000';
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    ctx.setTransform(scale, 0, 0, scale, 0, 0);
    ctx.save();
    ctx.beginPath();
    ctx.arc(CENTER, CENTER, SIZE / 2, 0, 2 * Math.PI);
    ctx.clip();
    nav.paint(ctx, now);
    ctx.restore();
  }
  requestAnimationFrame(frame);
}

// ---- touch ----

function toScreen(e) {
  const r = canvas.getBoundingClientRect();
  return { x: ((e.clientX - r.left) * SIZE) / r.width, y: ((e.clientY - r.top) * SIZE) / r.height };
}

let pointer = null; // only one finger at a time, as on the URC
canvas.addEventListener('pointerdown', (e) => {
  if (pointer !== null) return;
  pointer = e.pointerId;
  canvas.setPointerCapture(e.pointerId);
  nav.pointerDown(toScreen(e));
  e.preventDefault();
});
canvas.addEventListener('pointermove', (e) => {
  if (e.pointerId !== pointer) return;
  nav.pointerMove(toScreen(e));
});
canvas.addEventListener('pointerup', (e) => {
  if (e.pointerId !== pointer) return;
  pointer = null;
  nav.pointerUp(toScreen(e));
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

  fit();
  window.addEventListener('resize', fit);
  requestAnimationFrame(frame);

  window.urc = { nav, link, runScript, palette };
  if (params.get('script')) {
    await sleep(300);
    runScript(params.get('script'));
  }
}

start();
