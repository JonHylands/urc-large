// Roz's screens (run and sensors): their sizes and colours, and drawing
// helpers on top of draw.js. main/ui/screens/roz_draw.h.

import { k, DEG } from '../draw.js';
import { palette } from '../theme.js';

export const C = 240;            // screen centre
export const RANGE_MAX_MM = 1300; // the range sensors' short mode
export const CONE_MAX = 130;      // px for a cone at full range
export const CONE_HALF = 13.5;    // the sensors' 27 degree cones
export const OBSTACLE_MM = 250;   // Roz's FRONT/SIDE_SENSOR_OBSTACLE
export const NEAR_MM = 500;

// Design colours not in the theme palette.
export const ROZ = 0x2196f3;
export const SKY = 0x123a52;
export const GROUND = 0x3a2a1c;

export function rangeColor(mm) {
  if (mm < OBSTACLE_MM) return palette.alert;
  if (mm < NEAR_MM) return palette.warning;
  return palette.good;
}

export function mmText(mm) {
  return mm >= RANGE_MAX_MM ? 'clear' : (mm / 1000).toFixed(2);
}

export function metresText(mm) {
  return mm < 10000 ? `${(mm / 1000).toFixed(1)} m` : `${(mm / 1000).toFixed(0)} m`;
}

// Artificial horizon in a disc of radius R at c: sky, then the ground below a
// line tilted by roll and shifted 3 px per degree of pitch (nose up lowers it),
// its rim, and the fixed aircraft symbol.
export function drawAttitude(p, c, R, pitch, roll) {
  const ctx = p.ctx;
  const off = Math.max(-80, Math.min(80, pitch * 3));
  const ra = -roll * DEG;
  const dx = Math.cos(ra), dy = Math.sin(ra);   // along the horizon
  const nx = -dy, ny = dx;                      // toward the ground
  const mx = c.x + nx * off, my = c.y + ny * off;

  p.disc(c, R, SKY);
  ctx.save();
  ctx.beginPath();
  ctx.arc(c.x, c.y, R + 0.5, 0, 2 * Math.PI);
  ctx.clip();
  // The ground: the half-plane on the far side of the horizon, as a big quad.
  const L = 2 * R + 200;
  ctx.beginPath();
  ctx.moveTo(mx - dx * L, my - dy * L);
  ctx.lineTo(mx + dx * L, my + dy * L);
  ctx.lineTo(mx + dx * L + nx * L, my + dy * L + ny * L);
  ctx.lineTo(mx - dx * L + nx * L, my - dy * L + ny * L);
  ctx.closePath();
  ctx.fillStyle = `#${GROUND.toString(16).padStart(6, '0')}`;
  ctx.fill();
  ctx.restore();

  const d = (mx - c.x) * nx + (my - c.y) * ny;
  if (d < R) {
    const half = Math.sqrt(Math.max(0, R * R - d * d));
    p.line({ x: mx - dx * half, y: my - dy * half }, { x: mx + dx * half, y: my + dy * half }, k.text, 2);
  }
  p.ring(c, R + 4, 4, k.tickMinor);
  p.line({ x: c.x - 44, y: c.y }, { x: c.x - 14, y: c.y }, palette.title, 4);
  p.line({ x: c.x - 14, y: c.y }, { x: c.x - 6, y: c.y + 8 }, palette.title, 4);
  p.line({ x: c.x + 44, y: c.y }, { x: c.x + 14, y: c.y }, palette.title, 4);
  p.line({ x: c.x + 14, y: c.y }, { x: c.x + 6, y: c.y + 8 }, palette.title, 4);
  p.disc(c, 3, palette.title);
}
