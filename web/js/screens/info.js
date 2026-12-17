// A description over a window (main/ui/info_overlay.cpp): the screen dimmed,
// a rounded panel with a title, the text and "TAP TO CLOSE". A tap anywhere
// closes it; edge swipes do nothing while it's open.

import { k, mix, tint, drawText, lineHeight, textWidth, Painter, CENTER } from '../draw.js';
import { palette } from '../theme.js';

const PANEL_W = 364;
const PAD_H = 26, PAD_V = 22, ROW = 12;
const MAX_H = 400;

// Split `text` into lines no wider than `width` at `size` px.
export function wrapLines(text, size, width) {
  const out = [];
  for (const para of String(text).split('\n')) {
    let line = '';
    for (const word of para.split(/\s+/).filter(Boolean)) {
      const next = line ? line + ' ' + word : word;
      if (line && textWidth(next, size) > width) {
        out.push(line);
        line = word;
      } else {
        line = next;
      }
    }
    out.push(line);
  }
  return out;
}

export function infoOverlay(title, text, accent) {
  return {
    paint(p) {
      const ctx = p.ctx;
      p.rect(0, 0, 480, 480, { fill: palette.background, opa: 204 });
      const inner = PANEL_W - 2 * PAD_H;
      const headH = lineHeight(28);
      const hintH = lineHeight(14);
      const bodyLH = lineHeight(20) + 4;
      let lines = wrapLines(text, 20, inner);
      const room = MAX_H - 2 * PAD_V - headH - hintH - 2 * ROW;
      const fit = Math.max(1, Math.floor((room + 4) / bodyLH));
      if (lines.length > fit) lines = lines.slice(0, fit);
      const bodyH = lines.length * bodyLH - 4;
      const h = 2 * PAD_V + headH + bodyH + hintH + 2 * ROW;
      const x = CENTER - PANEL_W / 2, y = CENTER - h / 2;
      p.rect(x, y, PANEL_W, h, { fill: mix(k.coneBg, accent, 0.14), radius: 32, border: 3, borderCol: accent });
      let cy = y + PAD_V;
      drawText(ctx, title, CENTER, cy, { size: 28, color: tint(accent), valign: 'top', maxWidth: inner });
      cy += headH + ROW;
      drawText(ctx, lines.join('\n'), CENTER, cy, { size: 20, color: k.text, valign: 'top', lineSpace: 4 });
      cy += bodyH + ROW;
      drawText(ctx, 'TAP TO CLOSE', CENTER, cy, { size: 14, color: k.dim, valign: 'top', spacing: 3 });
    },
  };
}

// The dim "i" after a label that can be tapped for its description.
export function infoGlyph(p, c, color) {
  p.disc(c, 12, 0, 0, 2, color);
  drawText(p.ctx, 'i', c.x, c.y, { size: 14, color });
}

export { Painter };
