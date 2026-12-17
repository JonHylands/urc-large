// Windows, chains and the navigator: main/ui/nav/ in JavaScript.
//
//  * A Window is one full screen. It paints itself (background included)
//    and has hit areas (buttons) that it adds in build().
//  * A WindowChain is a ring of windows: swipe in from the right edge for the
//    next one, from the left edge for the previous one.
//  * The Navigator holds a stack of chains. Swiping up from the bottom edge
//    pops a level; a window can ask for that swipe to be held first.
//
// Screens slide as LVGL's screen-load animations do, and the edge arcs,
// chevrons and page dots are drawn on top of everything.

import { Painter, polar, css, drawText, drawPill, chevron, SIZE, CENTER, BLACK } from './draw.js';
import { palette } from './theme.js';
import * as backdrop from './backdrop.js';

const SIDE_ZONE = 70;
const SIDE_HALF_SPAN = 150;
const BOTTOM_ZONE = 80;
const BOTTOM_HALF_SPAN = 130;
const TRIGGER = 70;
const ANIM_MS = 220;
const TAP_SLOP = 24; // a press that moves further than this is no longer a tap

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------

const allWindows = new Set();

export class Window {
  constructor(name) {
    this.name = name;
    this.built = false;
    this.hits = [];
    this.pressed = null; // the hit being pressed
    this.overlay = null; // a modal overlay (info.js), drawn on top; takes every tap
    this.timers = [];
    allWindows.add(this);
  }

  // ---- for subclasses ----
  build() {}                   // add hits; called before the first paint and after a theme change
  paint(p, now) {}             // paint the whole screen (p: Painter, p.ctx the canvas)
  onActivate() {}
  onDeactivate() {}
  popHoldMs() { return 0; }
  popHoldHint() { return 'hold to go back'; }
  ownsEdgePresses() { return false; }

  // A hit area: {rect: [x, y, w, h]} or {circle: [cx, cy, r]} or {screen: true},
  // with onTap(p), and optionally onPress(p), onRelease(), onDrag(p), enabled().
  // The last added is on top.
  addHit(h) {
    this.hits.push(h);
    return h;
  }

  isPressed(h) { return this.pressed === h; }

  // A timer that runs while the window is current (stopped when it isn't).
  every(ms, fn) {
    const id = setInterval(() => {
      fn();
      this.invalidate();
    }, ms);
    this.timers.push(id);
    return id;
  }

  stopTimers() {
    for (const id of this.timers) clearInterval(id);
    this.timers = [];
  }

  invalidate() { Navigator.get().invalidate(); }

  get nav() { return Navigator.get(); }

  // ---- used by the navigator ----
  ensureBuilt() {
    if (this.built) return;
    this.hits = [];
    this.build();
    this.built = true;
  }

  discard() {
    this.built = false;
    this.overlay = null;
  }

  static all() { return allWindows; }

  hitAt(pt) {
    for (let i = this.hits.length - 1; i >= 0; i--) {
      const h = this.hits[i];
      if (h.enabled && !h.enabled()) continue;
      if (contains(h, pt)) return h;
    }
    return null;
  }

  press(pt) {
    this.pressStart = pt;
    if (this.overlay) {
      this.pressed = this.overlay;
    } else {
      this.pressed = this.hitAt(pt);
      this.pressed?.onPress?.(pt);
    }
    this.invalidate();
  }

  move(pt) {
    const h = this.pressed;
    if (!h) return;
    if (h.onDrag) {
      h.onDrag(pt);
      this.invalidate();
      return;
    }
    const moved = Math.hypot(pt.x - this.pressStart.x, pt.y - this.pressStart.y);
    if (moved > TAP_SLOP || (h !== this.overlay && !contains(h, pt))) this.cancelPress();
  }

  release(pt) {
    const h = this.pressed;
    this.pressed = null;
    if (!h) return;
    h.onRelease?.();
    this.invalidate();
    if (h === this.overlay) {
      // An overlay with buttons handles its own taps (tap(pt) returns true to close).
      if (!h.tap || h.tap(pt)) this.closeOverlay();
    } else {
      h.onTap?.(pt);
    }
  }

  cancelPress() {
    if (!this.pressed) return;
    this.pressed.onRelease?.();
    this.pressed = null;
    this.invalidate();
  }

  openOverlay(o) {
    this.overlay = o;
    Navigator.get().setModal(true);
    this.invalidate();
  }

  closeOverlay() {
    if (!this.overlay) return;
    this.overlay.onClose?.();
    this.overlay = null;
    Navigator.get().setModal(false);
    this.invalidate();
  }

  paintAll(p, now) {
    this.paint(p, now);
    if (this.overlay) this.overlay.paint(p, now);
  }
}

function contains(h, pt) {
  if (h.screen) return true;
  if (h.rect) {
    const [x, y, w, hgt] = h.rect;
    return pt.x >= x && pt.x < x + w && pt.y >= y && pt.y < y + hgt;
  }
  if (h.circle) {
    const [cx, cy, r] = h.circle;
    return Math.hypot(pt.x - cx, pt.y - cy) <= r;
  }
  if (h.paint) return true; // an overlay
  return false;
}

// ---------------------------------------------------------------------------
// WindowChain
// ---------------------------------------------------------------------------

export class WindowChain {
  constructor(name, windows, start = 0) {
    this.name = name;
    this.windows = windows;
    this.index = start < windows.length ? start : 0;
  }
  current() { return this.windows[this.index]; }
  get size() { return this.windows.length; }
  scrollable() { return this.windows.length > 1; }
  step(delta) {
    const n = this.windows.length;
    if (n) this.index = (((this.index + delta) % n) + n) % n;
  }
  select(w) {
    const i = this.windows.indexOf(w);
    if (i >= 0) this.index = i;
    return i >= 0;
  }
}

// ---------------------------------------------------------------------------
// Navigator
// ---------------------------------------------------------------------------

const Edge = { None: 0, Left: 1, Right: 2, Bottom: 3 };
const Transition = { None: 0, Next: 1, Previous: 2, Push: 3, Pop: 4 };

let instance = null;

export class Navigator {
  static get() {
    if (!instance) instance = new Navigator();
    return instance;
  }

  constructor() {
    this.stack = [];
    this.anim = null; // {from, to, type, t0}
    this.dirty = true;
    this.modal = false;
    this.tracking = false;
    this.edge = Edge.None;
    this.start = { x: 0, y: 0 };
    this.owned = false;
    this.holding = false;
    this.holdStart = 0;
    this.holdMs = 0;
    this.holdHint = '';
    this.wakeLock = null;
    this.onChange = null; // called after every navigation (main.js: the URL hash)
  }

  invalidate() { this.dirty = true; }

  current() { return this.stack.length ? this.stack[this.stack.length - 1].current() : null; }
  currentChain() { return this.stack.length ? this.stack[this.stack.length - 1] : null; }
  get depth() { return this.stack.length; }

  // A window is pushed as a one-window chain.
  push(chainOrWindow) {
    const chain = chainOrWindow instanceof Window ? new WindowChain(chainOrWindow.name, [chainOrWindow]) : chainOrWindow;
    if (!chain || !chain.size) return;
    if (this.stack.includes(chain)) {
      console.warn(`chain '${chain.name}' is already on the stack`);
      return;
    }
    const old = this.current();
    this.stack.push(chain);
    this.show(old, old ? Transition.Push : Transition.None);
  }

  pop() {
    if (this.stack.length <= 1) return;
    const old = this.current();
    this.stack.pop();
    this.show(old, Transition.Pop);
  }

  // Pop levels until `depth` are left, in one transition.
  popTo(depth) {
    depth = Math.max(depth, 1);
    if (this.stack.length <= depth) return;
    const old = this.current();
    this.stack.length = depth;
    this.show(old, Transition.Pop);
  }

  next() {
    const c = this.currentChain();
    if (!c || !c.scrollable()) return;
    const old = this.current();
    c.step(+1);
    this.show(old, Transition.Next);
  }

  previous() {
    const c = this.currentChain();
    if (!c || !c.scrollable()) return;
    const old = this.current();
    c.step(-1);
    this.show(old, Transition.Previous);
  }

  show(old, t) {
    const w = this.current();
    if (!w || w === old) return;
    if (old) {
      old.cancelPress();
      old.closeOverlay();
      old.stopTimers();
      old.onDeactivate();
    }
    w.ensureBuilt();
    w.onActivate();
    this.anim = t === Transition.None ? null : { from: old, to: w, type: t, t0: performance.now() };
    this.invalidate();
    const c = this.currentChain();
    console.log(`${old ? old.name : '-'} -> ${w.name}  [chain '${c.name}' ${c.index + 1}/${c.size}, depth ${this.stack.length}]`);
    this.onChange?.();
  }

  // The theme changed: rebuild every window.
  rebuildAll() {
    const w = this.current();
    for (const each of Window.all()) each.discard();
    backdrop.clear();
    if (w) {
      w.stopTimers();
      w.ensureBuilt();
      w.onActivate();
    }
    this.invalidate();
  }

  setModal(m) { this.modal = m; }

  // Run screens keep the screen on (where the browser allows it).
  setScreensaverEnabled(enabled) {
    if (!enabled) {
      navigator.wakeLock?.request('screen').then((l) => { this.wakeLock = l; }, () => {});
    } else if (this.wakeLock) {
      this.wakeLock.release().catch(() => {});
      this.wakeLock = null;
    }
  }

  // ---- painting ----

  animating() { return !!this.anim || this.holding; }

  paint(ctx, now) {
    this.dirty = false;
    const p = new Painter(ctx);
    const w = this.current();
    if (this.holding) this.updateHold(now);
    if (this.anim) {
      const f = Math.min(1, (now - this.anim.t0) / ANIM_MS);
      const e = 1 - Math.pow(1 - f, 3); // ease out
      const { from, to, type } = this.anim;
      const at = (win, dx, dy) => {
        if (!win) return;
        ctx.save();
        ctx.translate(dx, dy);
        win.paintAll(p, now);
        ctx.restore();
      };
      switch (type) {
        case Transition.Next: at(from, -SIZE * e, 0); at(to, SIZE * (1 - e), 0); break;
        case Transition.Previous: at(from, SIZE * e, 0); at(to, -SIZE * (1 - e), 0); break;
        case Transition.Push: at(from, 0, 0); at(to, 0, SIZE * (1 - e)); break;   // comes up from below (Jon)
        case Transition.Pop: at(to, 0, 0); at(from, 0, -SIZE * e); break;   // leaves the way the swipe went (up)
      }
      if (f >= 1) this.anim = null;
    } else if (w) {
      w.paintAll(p, now);
    }
    this.paintChrome(p, ctx);
  }

  paintChrome(p, ctx) {
    const c = this.currentChain();
    const sides = c && c.scrollable();
    const back = this.stack.length > 1;
    const o = { x: CENTER, y: CENTER };
    // Edge arcs (LVGL's 330..30, 150..210 and 60..120, from 3 o'clock).
    if (sides) {
      p.arc(o, SIZE / 2, 6, 60, 120, palette.scroll, 178, true);
      p.arc(o, SIZE / 2, 6, 240, 300, palette.scroll, 178, true);
      chevron(ctx, 'left', 25, CENTER, palette.scroll, 204);
      chevron(ctx, 'right', SIZE - 25, CENTER, palette.scroll, 204);
      // Page dots.
      const n = c.size, d = 10, gap = 8;
      const total = n * d + (n - 1) * gap;
      for (let i = 0; i < n; i++) {
        p.disc({ x: CENTER - total / 2 + i * (d + gap) + d / 2, y: 16 + d / 2 }, d / 2 - 0.5, i === c.index ? palette.title : palette.button);
      }
    }
    if (back) {
      p.arc(o, SIZE / 2, 6, 150, 210, palette.scroll, 178, true);
      chevron(ctx, 'up', CENTER, SIZE - 23, palette.scroll, 204);
    }
    if (this.holding) {
      const d = (50 * Math.min(1, (performance.now() - this.holdStart) / this.holdMs));
      if (d > 0) p.arc(o, (SIZE - 8) / 2, 12, 180 - d, 180 + d, palette.warning, 255, true);
      drawPill(ctx, this.holdHint, CENTER, SIZE - 96 - 21, { size: 28, color: palette.warning, bg: BLACK, bgOpa: 178 });
    }
  }

  // ---- input: edge swipes, hold-to-pop, then the window ----

  edgeAt(pt) {
    const c = this.currentChain();
    const sides = c && c.scrollable();
    const back = this.stack.length > 1;
    if (sides && Math.abs(pt.y - CENTER) < SIDE_HALF_SPAN) {
      if (pt.x < SIDE_ZONE) return Edge.Left;
      if (pt.x >= SIZE - SIDE_ZONE) return Edge.Right;
    }
    if (back && pt.y >= SIZE - BOTTOM_ZONE && Math.abs(pt.x - CENTER) < BOTTOM_HALF_SPAN) return Edge.Bottom;
    // The web URC's canvas reaches past the circle: a swipe up may start
    // anywhere below it (the bottom of the round screen is hard to hit).
    if (back && pt.y >= SIZE && Math.abs(pt.x - CENTER) < CENTER) return Edge.Bottom;
    return Edge.None;
  }

  // Off the round screen.
  outside(pt) { return Math.hypot(pt.x - CENTER, pt.y - CENTER) > CENTER + 6; }

  pointerDown(pt) {
    const w = this.current();
    if (!w) return;
    this.tracking = true;
    this.start = pt;
    this.edge = this.modal ? Edge.None : this.edgeAt(pt);
    // A press off the screen is only ever a swipe: the window never sees it.
    this.owned = (this.edge !== Edge.None && w.ownsEdgePresses()) || this.outside(pt);
    if (!this.owned) w.press(pt);
  }

  pointerMove(pt) {
    if (!this.tracking) return;
    const w = this.current();
    if (this.holding) return;
    if (this.edge !== Edge.None) {
      const dx = pt.x - this.start.x, dy = pt.y - this.start.y;
      let fire = false;
      switch (this.edge) {
        case Edge.Left: fire = dx >= TRIGGER && Math.abs(dy) < dx; break;
        case Edge.Right: fire = -dx >= TRIGGER && Math.abs(dy) < -dx; break;
        case Edge.Bottom: fire = -dy >= TRIGGER && Math.abs(dx) < -dy; break;
      }
      if (fire) {
        const edge = this.edge;
        this.edge = Edge.None;
        w.cancelPress();
        if (edge === Edge.Bottom && w.popHoldMs() > 0) {
          this.beginHold(w.popHoldMs(), w.popHoldHint());
          return;
        }
        this.tracking = false;
        this.run(edge);
        return;
      }
    }
    if (!this.owned) w?.move(pt);
  }

  pointerUp(pt) {
    if (this.holding) this.endHold(); // let go too soon
    if (!this.tracking) return;
    this.tracking = false;
    this.edge = Edge.None;
    if (!this.owned) this.current()?.release(pt);
    this.owned = false;
  }

  pointerCancel() {
    if (this.holding) this.endHold();
    this.tracking = false;
    this.edge = Edge.None;
    this.current()?.cancelPress();
  }

  run(edge) {
    if (edge === Edge.Left) this.previous();
    else if (edge === Edge.Right) this.next();
    else if (edge === Edge.Bottom) this.pop();
  }

  beginHold(ms, hint) {
    this.holding = true;
    this.holdStart = performance.now();
    this.holdMs = ms;
    this.holdHint = hint;
    this.invalidate();
  }

  updateHold(now) {
    if (now - this.holdStart >= this.holdMs) {
      this.endHold();
      this.tracking = false;
      this.pop();
    }
  }

  endHold() {
    this.holding = false;
    this.invalidate();
  }
}
