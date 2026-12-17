// The backdrop for "choose this" windows (and the leaf windows): a vertical
// gradient lit a little from the top and tinted with an accent, fading to the
// theme's background at the bottom. The same stops as main/ui/backdrop.cpp;
// the browser has 24-bit colour, so it needs no dithering.

import { palette, currentTheme } from './theme.js';
import { css, SIZE } from './draw.js';

const ACCENT_MIX = 0.14;
const TOP_LIFT = [0x10, 0x1a, 0x1f];
const MID_LIFT = [0x07, 0x0c, 0x0f];
const MID_AT = 0.58;
const LIGHT_ACCENT_MIX = 0.08;
const LIGHT_DARKEN = 0.1;
const STRENGTH = 2.0; // as on the board: twice the design canvas's

const cache = new Map();

function stops(accent) {
  const ch = (c, s) => (c >> s) & 255;
  const bg = [ch(palette.background, 16), ch(palette.background, 8), ch(palette.background, 0)];
  const acc = [ch(accent, 16), ch(accent, 8), ch(accent, 0)];
  const dark = currentTheme().dark;
  const top = [], mid = [], bottom = [];
  for (let c = 0; c < 3; c++) {
    if (dark) {
      const lifted = Math.min(255, bg[c] + TOP_LIFT[c]);
      top[c] = lifted + (acc[c] - lifted) * ACCENT_MIX;
      mid[c] = Math.min(255, bg[c] + MID_LIFT[c]);
      bottom[c] = bg[c];
    } else {
      top[c] = bg[c] + (acc[c] - bg[c]) * LIGHT_ACCENT_MIX;
      bottom[c] = bg[c] * (1 - LIGHT_DARKEN);
      mid[c] = top[c] + (bottom[c] - top[c]) * MID_AT;
    }
    const stretch = (v) => Math.min(255, Math.max(0, bg[c] + (v - bg[c]) * STRENGTH));
    top[c] = stretch(top[c]);
    mid[c] = stretch(mid[c]);
    bottom[c] = stretch(bottom[c]);
  }
  const col = (v) => (Math.round(v[0]) << 16) | (Math.round(v[1]) << 8) | Math.round(v[2]);
  return [col(top), col(mid), col(bottom)];
}

// Fill the screen with the backdrop for `accent`.
export function paint(ctx, accent) {
  let grad = cache.get(accent);
  if (!grad) {
    const [top, mid, bottom] = stops(accent);
    grad = ctx.createLinearGradient(0, 0, 0, SIZE);
    grad.addColorStop(0, css(top));
    grad.addColorStop(MID_AT, css(mid));
    grad.addColorStop(1, css(bottom));
    cache.set(accent, grad);
  }
  ctx.fillStyle = grad;
  ctx.fillRect(0, 0, SIZE, SIZE);
}

// The plain theme background.
export function plain(ctx) {
  ctx.fillStyle = css(palette.background);
  ctx.fillRect(0, 0, SIZE, SIZE);
}

// Forget the gradients: the theme changed.
export function clear() { cache.clear(); }
