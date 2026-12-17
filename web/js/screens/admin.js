// The admin chain (level 0): ADMIN, THEMES, DIAGNOSTICS.
// main/ui/screens/admin_window.cpp, theme_window.cpp, diagnostics_window.cpp.

import { Window, Navigator } from '../nav.js';
import { k, css, drawText, checkSymbol, textWidth, lineHeight } from '../draw.js';
import { palette, themeCount, theme, currentIndex, setTheme } from '../theme.js';
import { Link } from '../link.js';
import { deviceBattery } from '../battery.js';
import * as backdrop from '../backdrop.js';

const TITLE = 'UNIVERSAL\nROBOT\nCONFIGURER';

export class AdminWindow extends Window {
  constructor(robots) {
    super('ADMIN');
    this.robots = robots;
  }

  build() {
    // The title is the "choose a robot" button, as on the URC.
    const w = textWidth(TITLE, 40) + 40;
    const h = 3 * lineHeight(40) + 12 + 40;
    this.addHit({
      rect: [240 - w / 2, 200 - h / 2, w, h],
      onTap: () => {
        // Start on the robot this URC is linked to (the URC starts on the first).
        if (!this.nav.stack.includes(this.robots)) {
          const linked = this.robots.windows.find((win) => win.name === Link.get().robotName);
          if (linked) this.robots.select(linked);
        }
        this.nav.push(this.robots);
      },
    });
  }

  onActivate() { this.every(1000, () => {}); }

  paint(p) {
    const ctx = p.ctx;
    backdrop.paint(ctx, palette.scroll);
    drawText(ctx, TITLE, 240, 200, { size: 40, color: palette.title, lineSpace: 6 });
    drawText(ctx, 'tap to choose a robot', 240, 300, { size: 20, color: palette.default_text });

    // The URC shows its battery here; this shows the link, and the device's battery if known.
    const link = Link.get();
    const lines = [];
    let col;
    if (link.connected) {
      lines.push(`linked to ${link.robotName || '?'}`);
      col = palette.good;
    } else {
      lines.push('connecting' + '…');
      col = palette.warning;
    }
    const b = deviceBattery();
    if (b) lines.push(`Batt: ${Math.round(b.level * 100)}%${b.charging ? ' charging' : ''}`);
    drawText(ctx, lines.join('\n'), 240, 358 + (lines.length - 1) * 15, { size: 28, color: col });
  }
}

// ---------------------------------------------------------------------------

const BUTTON_W = 290, BUTTON_H = 66, GAP = 14;

export class ThemeWindow extends Window {
  constructor() { super('THEMES'); }

  build() {
    const n = themeCount();
    const total = n * BUTTON_H + (n - 1) * GAP;
    const top = 240 + 34 - total / 2;
    for (let i = 0; i < n; i++) {
      this.addHit({
        rect: [240 - BUTTON_W / 2, top + i * (BUTTON_H + GAP), BUTTON_W, BUTTON_H],
        index: i,
        onTap: () => {
          // After the tap: rebuilding discards this window's hits.
          setTimeout(() => {
            setTheme(i);
            Navigator.get().rebuildAll();
          }, 0);
        },
      });
    }
  }

  paint(p) {
    const ctx = p.ctx;
    backdrop.paint(ctx, palette.scroll);
    drawText(ctx, 'THEMES', 240, 46, { size: 48, color: palette.title, valign: 'top' });
    for (const h of this.hits) {
      const t = theme(h.index);
      const [x, y, w, hh] = h.rect;
      const selected = h.index === currentIndex();
      const pressed = this.isPressed(h);
      p.rect(x, y, w, hh, {
        fill: pressed ? t.palette.button : t.palette.background, radius: 12,
        border: selected ? 4 : 2, borderCol: t.palette.title,
      });
      const tw = textWidth(t.label, 28);
      if (selected) {
        checkSymbol(ctx, 240 - tw / 2 - 8, y + hh / 2, t.palette.title, 10);
        drawText(ctx, t.label, 240 + 14, y + hh / 2, { size: 28, color: t.palette.title });
      } else {
        drawText(ctx, t.label, 240, y + hh / 2, { size: 28, color: t.palette.title });
      }
    }
  }
}

// ---------------------------------------------------------------------------

// The URC's checks its hardware (touch, colour order, backlight, buzzer); here,
// the touch and the link.
export class DiagnosticsWindow extends Window {
  constructor() {
    super('DIAGNOSTICS');
    this.touch = null;
  }

  build() {
    this.addHit({
      screen: true,
      onPress: (pt) => { this.touch = pt; },
      onDrag: (pt) => { this.touch = pt; },
      onTap: () => {},
    });
  }

  onActivate() { this.every(500, () => {}); }

  paint(p) {
    const ctx = p.ctx;
    backdrop.paint(ctx, palette.scroll);
    drawText(ctx, 'DIAGNOSTICS', 240, 62, { size: 28, color: palette.title, valign: 'top' });
    const dpr = window.devicePixelRatio || 1;
    drawText(ctx, `${window.innerWidth}x${window.innerHeight} css px, x${dpr.toFixed(2)}`, 240, 100, { size: 20, color: palette.default_text, valign: 'top' });

    const swatches = [[0xff0000, 'R'], [0x00ff00, 'G'], [0x0000ff, 'B']];
    swatches.forEach(([c, label], i) => {
      const x = 240 + (i - 1) * 70;
      p.rect(x - 28, 240 - 40 - 28, 56, 56, { fill: c, radius: 8 });
      drawText(ctx, label, x, 240 - 40, { size: 20, color: 0xffffff });
    });

    const t = this.touch;
    drawText(ctx, t ? `touch ${Math.round(t.x)}, ${Math.round(t.y)}` : 'touch -, -', 240, 256, { size: 20, color: palette.default_text });
    if (t) {
      p.ring(t, 18, 3, palette.title);
      p.disc(t, 3, palette.title);
    }

    const link = Link.get();
    const lines = [
      link.connected ? `link: ${link.robotName}` : 'link: down',
      `rx ${link.rx}   tx ${link.tx}   failed ${link.txFailed}`,
    ];
    drawText(ctx, lines.join('\n'), 240, 316, { size: 20, color: link.connected ? palette.good : palette.alert, lineSpace: 4 });
    drawText(ctx, location.host || 'file', 240, 372, { size: 14, color: k.dim });
  }
}
