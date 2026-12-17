// Colour themes, from the same theme-*.json files as the URC (data/), copied
// to web/themes/ and listed in web/themes/index.json. The colours are 0xRRGGBB
// numbers; draw.js turns them into CSS.
//
// As on the URC (main/ui/theme.cpp): missing colours fall back to
// modern_dark's, the instrument colours to a dark or light set that matches
// the background, and "dark" follows the background unless the file says.

function rgb(r, g, b) { return (r << 16) | (g << 8) | b; }

function darkInstruments() {
  return {
    text: 0xECEFF1, dim: 0x8A9BA3, panel: 0x0E1A1F, panel_edge: 0x22343B,
    ring: 0x1C2529, tick: 0xB0BEC5, tick_minor: 0x546E7A, grid: 0x122026,
  };
}

function lightInstruments() {
  return {
    text: 0x263238, dim: 0x546E7A, panel: 0xECEFF1, panel_edge: 0xCFD8DC,
    ring: 0xB0BEC5, tick: 0x455A64, tick_minor: 0x90A4AE, grid: 0xDDE3E6,
  };
}

function builtin() {
  return {
    id: 'modern_dark',
    label: 'MODERN DARK',
    dark: true,
    palette: {
      background: rgb(0, 0, 0), title: rgb(255, 235, 59), label: rgb(0, 188, 212),
      good: rgb(76, 175, 80), warning: rgb(255, 193, 7), alert: rgb(244, 67, 54),
      button: rgb(96, 125, 139), list: rgb(96, 125, 139), scroll: rgb(0, 150, 136),
      ...darkInstruments(),
    },
  };
}

const ROLES = {
  background: 'background', title: 'title', label: 'label', good_label: 'good',
  warning_label: 'warning', alert_label: 'alert', button: 'button', list: 'list', scroll: 'scroll',
};
const OPTIONAL = ['text', 'dim', 'panel', 'panel_edge', 'ring', 'tick', 'tick_minor', 'grid'];

function readColor(colors, key) {
  const c = colors[key];
  if (!Array.isArray(c) || c.length !== 3 || !c.every((v) => typeof v === 'number')) return undefined;
  const [r, g, b] = c.map((v) => Math.max(0, Math.min(255, Math.round(v))));
  return rgb(r, g, b);
}

function parse(id, json) {
  const t = builtin();
  t.id = id;
  t.label = String(json.name || id).replace(/_/g, ' ').toUpperCase();
  const colors = json.colors || {};
  for (const [key, field] of Object.entries(ROLES)) {
    const c = readColor(colors, key);
    if (c !== undefined) t.palette[field] = c;
  }
  if (typeof json.dark === 'boolean') {
    t.dark = json.dark;
  } else {
    const bg = t.palette.background;
    const lum = (((bg >> 16) & 255) * 299 + ((bg >> 8) & 255) * 587 + (bg & 255) * 114) / 1000;
    t.dark = lum < 128;
  }
  Object.assign(t.palette, t.dark ? darkInstruments() : lightInstruments());
  for (const key of OPTIONAL) {
    const c = readColor(colors, key);
    if (c !== undefined) t.palette[key] = c;
  }
  // LVGL's default theme colours plain labels (no colour set) with these.
  t.palette.default_text = t.dark ? 0xFAFAFA : 0x212121;
  return t;
}

const themes = [];
let current = 0;
// The live palette: one object, updated in place by setTheme(), like the
// URC's palette(), so code can hold on to it.
export const palette = { ...builtin().palette, default_text: 0xFAFAFA };

const STORAGE_KEY = 'urc.theme';

export async function loadThemes(base = 'themes/') {
  themes.length = 0;
  try {
    const index = await (await fetch(base + 'index.json', { cache: 'no-cache' })).json();
    for (const file of index) {
      const m = /^theme-(.+)\.json$/.exec(file);
      if (!m) continue;
      try {
        const json = await (await fetch(base + file, { cache: 'no-cache' })).json();
        themes.push(parse(m[1], json));
      } catch (err) {
        console.warn('theme', file, err);
      }
    }
  } catch (err) {
    console.warn('no theme index', err);
  }
  if (!themes.length) themes.push(parse('modern_dark', { colors: {} }));
  themes.sort((a, b) => (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
  const wanted = localStorage.getItem(STORAGE_KEY) || 'modern_dark';
  current = Math.max(0, themes.findIndex((t) => t.id === wanted));
  Object.assign(palette, themes[current].palette);
}

export function themeCount() { return themes.length; }
export function theme(i) { return themes[i]; }
export function currentTheme() { return themes[current]; }
export function currentIndex() { return current; }

// Switch theme and save it. Follow with Navigator.rebuildAll().
export function setTheme(i) {
  if (i < 0 || i >= themes.length || i === current) return;
  current = i;
  Object.assign(palette, themes[current].palette);
  localStorage.setItem(STORAGE_KEY, themes[current].id);
}
