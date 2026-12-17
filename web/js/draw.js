// Drawing helpers: the web counterpart of main/ui/draw.h. Everything is in
// the URC's screen coordinates (480 x 480, y down); angles are degrees with 0
// up and clockwise positive, as on the URC. Colours are 0xRRGGBB numbers and
// opacities 0..255 (LVGL's LV_OPA_*).

import { palette, currentTheme } from './theme.js';

export const SIZE = 480;
export const CENTER = 240;
export const DEG = Math.PI / 180;

export const OPA = { TRANSP: 0, 10: 25, 20: 51, 30: 76, 40: 102, 50: 127, 60: 153, 70: 178, 80: 204, 90: 229, COVER: 255 };

// The instrument colours, from the live palette (they follow the theme).
export const k = {
  get text() { return palette.text; },
  get dim() { return palette.dim; },
  get coneBg() { return palette.panel; },
  get coneBgEdge() { return palette.panel_edge; },
  get ring() { return palette.ring; },
  get tickMajor() { return palette.tick; },
  get tickMinor() { return palette.tick_minor; },
  get grid() { return palette.grid; },
};

export function hex(s) { return parseInt(String(s).replace('#', ''), 16) & 0xffffff; }

export function css(col, opa = 255) {
  const r = (col >> 16) & 255, g = (col >> 8) & 255, b = col & 255;
  return opa >= 255 ? `rgb(${r},${g},${b})` : `rgba(${r},${g},${b},${(opa / 255).toFixed(3)})`;
}

// `f` of the way from a to b.
export function mix(a, b, f) {
  const ch = (s) => {
    const x = (a >> s) & 255, y = (b >> s) & 255;
    return Math.round(x + (y - x) * f) & 255;
  };
  return (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

export const WHITE = 0xffffff;
export const BLACK = 0x000000;

// An accent made easier to read as text: lighter on dark themes, darker on light.
export function tint(accent) {
  return currentTheme().dark ? mix(accent, WHITE, 0.4) : mix(accent, BLACK, 0.3);
}

// lv_color_lighten: mix toward white by lvl/255.
export function lighten(c, lvl) { return mix(c, WHITE, lvl / 255); }
export function darken(c, lvl) { return mix(c, BLACK, lvl / 255); }

export function polar(o, angle, r) {
  const a = angle * DEG;
  return { x: o.x + r * Math.sin(a), y: o.y - r * Math.cos(a) };
}

export function wrap360(a) {
  a %= 360;
  return a < 0 ? a + 360 : a;
}

export function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)); }

// ---- text ----

// The URC uses Montserrat (LVGL's built-in fonts) at 14, 20, 28, 40 and 48 px;
// 20 is the default. Any size works here.
export const FONT_FAMILY = 'Montserrat, system-ui, sans-serif';
export function font(size) { return `500 ${size}px ${FONT_FAMILY}`; }
// LVGL's Montserrat line heights, roughly.
export function lineHeight(size) { return Math.round(size * 1.1) + 1; }

// ---- the painter ----

export class Painter {
  constructor(ctx) {
    this.ctx = ctx;
  }

  // An arc band `width` px wide inside radius r, from a0 to a1 (0 = up, clockwise).
  arc(c, r, width, a0, a1, col, opa = 255, rounded = false) {
    if (r <= 0 || width <= 0 || a1 === a0) return;
    const ctx = this.ctx;
    width = Math.min(width, r);
    const s = (a0 - 90) * DEG, e = (a1 - 90) * DEG;
    ctx.save();
    if (width >= r && !rounded) {
      // A filled sector.
      ctx.beginPath();
      ctx.moveTo(c.x, c.y);
      ctx.arc(c.x, c.y, r, s, e);
      ctx.closePath();
      ctx.fillStyle = css(col, opa);
      ctx.fill();
    } else {
      ctx.beginPath();
      ctx.arc(c.x, c.y, r - width / 2, s, e);
      ctx.lineWidth = width;
      ctx.lineCap = rounded ? 'round' : 'butt';
      ctx.strokeStyle = css(col, opa);
      ctx.stroke();
    }
    ctx.restore();
  }

  // A filled sector.
  wedge(c, angle, half, r, col, opa = 255) {
    this.arc(c, r, r, angle - half, angle + half, col, opa);
  }

  line(a, b, col, w, opa = 255) {
    const ctx = this.ctx;
    ctx.save();
    ctx.beginPath();
    ctx.moveTo(a.x, a.y);
    ctx.lineTo(b.x, b.y);
    ctx.lineWidth = w;
    ctx.lineCap = 'round';
    ctx.strokeStyle = css(col, opa);
    ctx.stroke();
    ctx.restore();
  }

  polyline(pts, col, w, opa = 255) {
    if (pts.length < 2) return;
    const ctx = this.ctx;
    ctx.save();
    ctx.beginPath();
    ctx.moveTo(pts[0].x, pts[0].y);
    for (let i = 1; i < pts.length; i++) ctx.lineTo(pts[i].x, pts[i].y);
    ctx.lineWidth = w;
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    ctx.strokeStyle = css(col, opa);
    ctx.stroke();
    ctx.restore();
  }

  dashedLine(a, b, col, w, dash, gap) {
    const ctx = this.ctx;
    ctx.save();
    ctx.setLineDash([dash, gap]);
    this.line(a, b, col, w);
    ctx.restore();
  }

  // A sector's outline: its arc and two radii.
  wedgeOutline(c, angle, half, r, col, w) {
    this.arc(c, r + w / 2, w, angle - half, angle + half, col);
    this.line(c, polar(c, angle - half, r), col, w);
    this.line(c, polar(c, angle + half, r), col, w);
  }

  // A full ring `width` wide inside radius r.
  ring(c, r, width, col, opa = 255) {
    const ctx = this.ctx;
    ctx.save();
    ctx.beginPath();
    ctx.arc(c.x, c.y, r + 0.5 - width / 2, 0, 2 * Math.PI);
    ctx.lineWidth = width;
    ctx.strokeStyle = css(col, opa);
    ctx.stroke();
    ctx.restore();
  }

  // A dashed arc: arcs `dash` degrees long, `dash` apart.
  dashedArc(c, r, a0, a1, dash, col, opa = 255) {
    for (let a = a0; a < a1; a += 2 * dash) this.arc(c, r + 1, 2, a, Math.min(a + dash, a1), col, opa);
  }

  triangle(a, b, c, col, opa = 255) {
    const ctx = this.ctx;
    ctx.save();
    ctx.beginPath();
    ctx.moveTo(a.x, a.y);
    ctx.lineTo(b.x, b.y);
    ctx.lineTo(c.x, c.y);
    ctx.closePath();
    ctx.fillStyle = css(col, opa);
    ctx.fill();
    ctx.restore();
  }

  polygon(pts, col, opa = 255) {
    const ctx = this.ctx;
    ctx.save();
    ctx.beginPath();
    pts.forEach((p, i) => (i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y)));
    ctx.closePath();
    ctx.fillStyle = css(col, opa);
    ctx.fill();
    ctx.restore();
  }

  span(x0, x1, y, col) {
    this.ctx.fillStyle = css(col);
    this.ctx.fillRect(x0, y, x1 - x0 + 1, 1);
  }

  // A disc of radius r (LVGL's area is 2r + 1 across), optionally with a border inside it.
  disc(c, r, fill, opa = 255, border = 0, borderCol = BLACK) {
    const ctx = this.ctx;
    const R = r + 0.5;
    ctx.save();
    ctx.beginPath();
    ctx.arc(c.x, c.y, R, 0, 2 * Math.PI);
    if (opa > 0) {
      ctx.fillStyle = css(fill, opa);
      ctx.fill();
    }
    if (border > 0) {
      ctx.beginPath();
      ctx.arc(c.x, c.y, R - border / 2, 0, 2 * Math.PI);
      ctx.lineWidth = border;
      ctx.strokeStyle = css(borderCol);
      ctx.stroke();
    }
    ctx.restore();
  }

  square(c, half, col, border) {
    this.rect(c.x - half, c.y - half, 2 * half + 1, 2 * half + 1, { border, borderCol: col });
  }

  // A rectangle: fill, rounded corners, a border inside it.
  rect(x, y, w, h, { fill, opa = 255, radius = 0, border = 0, borderCol = BLACK, borderOpa = 255 } = {}) {
    const ctx = this.ctx;
    radius = Math.min(radius, w / 2, h / 2);
    const path = (inset) => {
      ctx.beginPath();
      if (radius > 0) ctx.roundRect(x + inset, y + inset, w - 2 * inset, h - 2 * inset, Math.max(0, radius - inset));
      else ctx.rect(x + inset, y + inset, w - 2 * inset, h - 2 * inset);
    };
    ctx.save();
    if (fill !== undefined && opa > 0) {
      path(0);
      ctx.fillStyle = css(fill, opa);
      ctx.fill();
    }
    if (border > 0) {
      path(border / 2);
      ctx.lineWidth = border;
      ctx.strokeStyle = css(borderCol, borderOpa);
      ctx.stroke();
    }
    ctx.restore();
  }

  // An image (images.js) centred on c; scale 256 = 1:1, as LVGL's.
  image(img, c, scale = 256, opa = 255) {
    if (!img || !img.ready) return;
    const w = (img.w * scale) / 256, h = (img.h * scale) / 256;
    const ctx = this.ctx;
    ctx.save();
    ctx.globalAlpha = opa / 255;
    ctx.drawImage(img.el, c.x - w / 2, c.y - h / 2, w, h);
    ctx.restore();
  }

  // Text centred on c (both ways).
  text(c, s, size, col, opa = 255) {
    drawText(this.ctx, s, c.x, c.y, { size, color: col, opa });
  }
}

// Text, drawn with Montserrat. align: 'center' | 'left' | 'right' about x;
// y is the line's middle (or its top with valign: 'top'). Multi-line text
// (\n) stacks lines `lineSpace` apart. spacing: letter spacing in px.
// maxWidth: cut with dots (LV_LABEL_LONG_MODE_DOTS). Returns the width.
export function drawText(ctx, s, x, y, {
  size = 20, color = palette.default_text, opa = 255, align = 'center', valign = 'middle',
  spacing = 0, lineSpace = 0, maxWidth = 0,
} = {}) {
  s = String(s ?? '');
  ctx.save();
  ctx.font = font(size);
  ctx.fillStyle = css(color, opa);
  ctx.textBaseline = 'middle';
  ctx.textAlign = 'left';
  const lines = s.split('\n');
  const lh = lineHeight(size) + lineSpace;
  let top = valign === 'top' ? y : y - (lh * lines.length - lineSpace) / 2;
  let widest = 0;
  for (let line of lines) {
    if (maxWidth > 0 && measure(ctx, line, spacing) > maxWidth) {
      while (line.length && measure(ctx, line + '...', spacing) > maxWidth) line = line.slice(0, -1);
      line += '...';
    }
    const w = measure(ctx, line, spacing);
    widest = Math.max(widest, w);
    let x0 = align === 'center' ? x - w / 2 : align === 'right' ? x - w : x;
    const cy = top + lineHeight(size) / 2 + size * 0.04;
    if (!spacing) {
      ctx.fillText(line, x0, cy);
    } else {
      for (const ch of line) {
        ctx.fillText(ch, x0, cy);
        x0 += ctx.measureText(ch).width + spacing;
      }
    }
    top += lh;
  }
  ctx.restore();
  return widest;
}

function measure(ctx, line, spacing) {
  const w = ctx.measureText(line).width;
  return spacing ? w + spacing * Math.max(0, [...line].length - 1) : w;
}

let measureCtx = null;
export function textWidth(s, size, spacing = 0) {
  if (!measureCtx) measureCtx = document.createElement('canvas').getContext('2d');
  measureCtx.font = font(size);
  return Math.max(...String(s).split('\n').map((l) => measure(measureCtx, l, spacing)));
}

// Text in a pill, like an LVGL label with a background and padding.
export function drawPill(ctx, s, x, y, { size = 20, color, bg = BLACK, bgOpa = 153, padH = 14, padV = 6, radius = 10, spacing = 0 } = {}) {
  const w = textWidth(s, size, spacing) + 2 * padH;
  const lines = String(s).split('\n').length;
  const h = lineHeight(size) * lines + 2 * padV;
  new Painter(ctx).rect(x - w / 2, y - h / 2, w, h, { fill: bg, opa: bgOpa, radius });
  drawText(ctx, s, x, y, { size, color, spacing });
  return { w, h };
}

// The symbols LVGL draws from its FontAwesome subset, as paths.
export function chevron(ctx, dir, x, y, col, opa = 255, s = 9) {
  const pts = {
    left: [[s * 0.5, -s], [-s * 0.5, 0], [s * 0.5, s]],
    right: [[-s * 0.5, -s], [s * 0.5, 0], [-s * 0.5, s]],
    up: [[-s, s * 0.5], [0, -s * 0.5], [s, s * 0.5]],
    down: [[-s, -s * 0.5], [0, s * 0.5], [s, -s * 0.5]],
  }[dir];
  ctx.save();
  ctx.beginPath();
  pts.forEach(([dx, dy], i) => (i ? ctx.lineTo(x + dx, y + dy) : ctx.moveTo(x + dx, y + dy)));
  ctx.lineWidth = 3.5;
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  ctx.strokeStyle = css(col, opa);
  ctx.stroke();
  ctx.restore();
}

export function playSymbol(ctx, x, y, col, s = 20) {
  new Painter(ctx).polygon([{ x: x - s * 0.55, y: y - s * 0.7 }, { x: x + s * 0.75, y }, { x: x - s * 0.55, y: y + s * 0.7 }], col);
}

export function checkSymbol(ctx, x, y, col, s = 10) {
  ctx.save();
  ctx.beginPath();
  ctx.moveTo(x - s, y);
  ctx.lineTo(x - s * 0.3, y + s * 0.7);
  ctx.lineTo(x + s, y - s * 0.7);
  ctx.lineWidth = 3.5;
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  ctx.strokeStyle = css(col);
  ctx.stroke();
  ctx.restore();
}

// Numbers as the URC's printf formats them.
export function fmt(v, digits = 0) { return Number(v).toFixed(digits); }
export function pad2(n) { return String(Math.trunc(n)).padStart(2, '0'); }
export const BULLET = '  •  ';
export const DEG_SIGN = '°';
export const ELLIPSIS = '…';
