// Missions, as the robot describes them (main/ui/screens/mission_menu.cpp and
// mission_windows.cpp):
//
//   MissionMenu    the MISSIONS card in a robot's menu. Asks the robot for its
//                  categories when the menu opens; tapping it opens the
//                  categories (a chain of cards), or the missions if there's
//                  only one category.
//   MissionWindow  one per mission: its name (tap for the description), a
//                  round RUN button and the link status.
//   RunWindow      the generic run screen: live telemetry, tap to pause.

import { Window, WindowChain, Navigator } from '../nav.js';
import { k, mix, tint, drawText, textWidth, playSymbol, BULLET, ELLIPSIS, DEG_SIGN, pad2, WHITE } from '../draw.js';
import { palette } from '../theme.js';
import { LoadState } from '../link.js';
import * as backdrop from '../backdrop.js';
import { CardWindow, drawTickRing, route, gauge, linkStatus, unlinkedStatus } from './cards.js';
import { infoOverlay, infoGlyph } from './info.js';
import { urcVolts } from '../battery.js';
import { camera } from '../camera.js';
import { song } from '../song.js';

const REASK_MS = 10000;

function defaultCategory() {
  return {
    name: 'Default',
    desc: "The robot hasn't described its missions: it's offline, or doesn't know how yet.",
    state: LoadState.Ready,
    count: 1,
    missions: [{
      name: 'Sample', screen: 'sample', steps: [],
      desc: 'A placeholder. It opens the generic run screen and sends nothing to the robot. The robot\'s own '
        + 'missions appear here once it\'s on and answers the URC.',
    }],
  };
}

function signature(c) {
  return JSON.stringify(c.missions.map((m) => [m.name, m.screen, m.desc, m.steps]));
}

// ---------------------------------------------------------------------------
// Run screens (main/ui/screens/run_screens.cpp): each module registers its own.
// ---------------------------------------------------------------------------

const runScreens = new Map();

// make(robot, category, mission, accent) -> a Window or WindowChain to push.
export function registerRunScreen(id, make) { runScreens.set(id, make); }

export function runMission(robot, category, mission, accent, defaultScreen) {
  const screen = mission.screen || defaultScreen;
  const nav = Navigator.get();
  console.log(`${robot.name}: ${category} / ${mission.name} on screen '${screen}'`);
  const make = runScreens.get(screen);
  if (make) {
    nav.push(make(robot, category, mission, accent));
  } else if (screen === 'sample') {
    nav.push(new RunWindow(robot, mission.name, accent, { category, sends: false }));
  } else {
    const hint = screen !== 'telemetry' ? `screen '${screen}' isn't on this URC: showing the generic one` : '';
    nav.push(new RunWindow(robot, mission.name, accent, { category, sends: true, hint }));
  }
}

// ---------------------------------------------------------------------------
// MissionMenu
// ---------------------------------------------------------------------------

export class MissionMenu {
  constructor(robot, accent, defaultScreen) {
    this.robot = robot;
    this.accent = accent;
    this.defaultScreen = defaultScreen;
    this.askedAt = 0;
    this.askedThisVisit = new Set();
    this.categoriesChain = null;
    this.categoriesSig = '';
    this.missionChains = new Map(); // name -> {sig, chain}
    this.waitingCategories = false;
    this.waitingCategory = '';
    this.waitingFrom = null;
    this.timer = null;
  }

  // The robot's menu opened.
  opened() {
    this.askedThisVisit.clear();
    if (!this.robot.configured()) return;
    this.robot.requestCategories();
    this.askedAt = performance.now();
  }

  categories() {
    const cat = this.robot.missions;
    const out = [];
    if (cat.state === LoadState.Ready || cat.categories.length) {
      for (const c of cat.categories) out.push({ data: c, accent: c.has_accent ? c.accent : this.accent, sample: false });
    }
    if (!out.length) out.push({ data: defaultCategory(), accent: this.accent, sample: true });
    return out;
  }

  item() {
    return {
      label: 'MISSIONS',
      action: () => this.tap(),
      preview: route(),
      status: (accent) => this.status(accent),
    };
  }

  status(accent) {
    const cat = this.robot.missions;
    if (!this.robot.configured()) return { text: 'sample only (no link)', color: k.dim };
    switch (cat.state) {
      case LoadState.Loading:
        return { text: 'loading missions' + ELLIPSIS, color: k.dim };
      case LoadState.Ready: {
        const cs = cat.categories;
        if (!cs.length) return { text: 'the robot has no missions', color: palette.warning };
        if (cs.length === 1) return { text: `${cs[0].count} missions${BULLET}${cs[0].name}`, color: tint(accent) };
        return { text: `${cs.length} categories`, color: tint(accent) };
      }
      default:
        if (performance.now() - this.askedAt > REASK_MS) {
          this.robot.requestCategories();
          this.askedAt = performance.now();
        }
        if (cat.state === LoadState.Failed && this.robot.online(5000)) {
          return { text: "robot didn't send missions", color: palette.warning };
        }
        return { text: 'offline' + BULLET + 'sample only', color: k.dim };
    }
  }

  tap() {
    if (this.robot.missions.state === LoadState.Loading) {
      this.waitingCategories = true;
      this.wait();
      return;
    }
    this.pushCategories();
  }

  pushCategories() {
    const cats = this.categories();
    if (cats.length === 1) {
      this.openCategory(cats[0].data.name);
      return;
    }
    const sig = JSON.stringify(cats.map((c) => [c.data.name, c.data.desc, c.accent]));
    if (!this.categoriesChain || sig !== this.categoriesSig) {
      const keep = this.categoriesChain ? this.categoriesChain.current().name : '';
      let start = 0;
      const windows = cats.map((c, i) => {
        const name = c.data.name;
        const label = name.toUpperCase();
        if (label === keep) start = i;
        return new CardWindow(`${this.robot.name} missions`.toUpperCase(), c.accent, {
          label,
          action: () => this.openCategory(name),
          preview: /calib/i.test(name) ? gauge() : route(),
          status: (accent) => this.categoryStatus(name, accent),
          info: c.data.desc,
        });
      });
      this.categoriesChain = new WindowChain(`${this.robot.name} categories`, windows, start);
      this.categoriesSig = sig;
    }
    Navigator.get().push(this.categoriesChain);
  }

  categoryStatus(name, accent) {
    const c = this.robot.missions.find(name);
    if (!c) return { text: '', color: k.dim };
    if (c.state === LoadState.Loading) return { text: 'loading' + ELLIPSIS, color: k.dim };
    if (c.state === LoadState.Failed && !c.missions.length) return { text: "couldn't load missions", color: palette.alert };
    return { text: `${c.count} mission${c.count === 1 ? '' : 's'}`, color: tint(accent) };
  }

  openCategory(name) {
    const c = this.categories().find((each) => each.data.name === name);
    if (!c) return;
    if (c.sample) {
      this.pushMissions(c);
      return;
    }
    const fresh = this.askedThisVisit.has(name) && c.data.state === LoadState.Ready;
    if (fresh) {
      this.pushMissions(c);
    } else if (c.data.state === LoadState.Loading) {
      this.waitingCategory = name;
      this.wait();
    } else {
      this.robot.requestMissions(name);
      this.askedThisVisit.add(name);
      this.waitingCategory = name;
      this.wait();
    }
  }

  pushMissions(c) {
    if (!c.data.missions.length) {
      console.warn(`${this.robot.name}: category ${c.data.name} has no missions`);
      return;
    }
    const sig = signature(c.data);
    let entry = this.missionChains.get(c.data.name);
    if (!entry || entry.sig !== sig) {
      const keep = entry ? entry.chain.current().name : '';
      let start = 0;
      const windows = c.data.missions.map((m, i) => {
        if (m.name === keep) start = i;
        return new MissionWindow(this.robot, m, c.data.name, c.accent, this.defaultScreen);
      });
      entry = { sig, chain: new WindowChain(`${this.robot.name} ${c.data.name}`, windows, start) };
      this.missionChains.set(c.data.name, entry);
    }
    Navigator.get().push(entry.chain);
  }

  wait() {
    this.waitingFrom = Navigator.get().current();
    if (!this.timer) this.timer = setInterval(() => this.poll(), 100);
  }

  poll() {
    const cat = this.robot.missions;
    if (Navigator.get().current() !== this.waitingFrom) {
      this.waitingCategories = false;
      this.waitingCategory = '';
    }
    if (this.waitingCategories && cat.state !== LoadState.Loading) {
      this.waitingCategories = false;
      this.pushCategories();
    }
    if (this.waitingCategory) {
      const c = cat.find(this.waitingCategory);
      if (!c) {
        this.waitingCategory = '';
      } else if (c.state !== LoadState.Loading) {
        const name = this.waitingCategory;
        this.waitingCategory = '';
        if (c.missions.length) {
          const each = this.categories().find((x) => x.data.name === name);
          if (each) this.pushMissions(each);
        }
      }
    }
    if (!this.waitingCategories && !this.waitingCategory) {
      clearInterval(this.timer);
      this.timer = null;
    }
    Navigator.get().invalidate();
  }
}

// ---------------------------------------------------------------------------
// MissionWindow
// ---------------------------------------------------------------------------

const RUN_C = { x: 240, y: 262 };
const RUN_R = 88;
const RUN_RING = 108;

export class MissionWindow extends Window {
  constructor(robot, mission, category, accent, defaultScreen) {
    super(mission.name);
    this.robot = robot;
    this.mission = mission;
    this.category = category;
    this.accent = accent;
    this.defaultScreen = defaultScreen;
  }

  build() {
    if (this.mission.desc) {
      // Clear of the side swipe zones (x < 70, x >= 410).
      this.titleHit = this.addHit({
        rect: [70, 66, 340, 72],
        onTap: () => this.openOverlay(infoOverlay(this.name, this.mission.desc, this.accent)),
      });
    }
    this.runHit = this.addHit({
      circle: [RUN_C.x, RUN_C.y, RUN_R],
      onTap: () => runMission(this.robot, this.category, this.mission, this.accent, this.defaultScreen),
    });
  }

  onActivate() { this.every(1000, () => {}); }

  paint(p) {
    const ctx = p.ctx;
    backdrop.paint(ctx, this.accent);
    drawTickRing(p, RUN_C, RUN_RING, k.ring);
    drawText(ctx, `${this.robot.name} ${this.category}`.toUpperCase(), 240, 48, { size: 14, color: k.dim, spacing: 4 });

    let size = 48, maxWidth = 0;
    let w = textWidth(this.name, size, 2);
    if (w > 330) {
      size = 40;
      w = textWidth(this.name, size, 2);
      if (w > 330) {
        maxWidth = 330;
        w = 330;
      }
    }
    const lit = this.titleHit && this.isPressed(this.titleHit);
    drawText(ctx, this.name, 240, 100, { size, color: lit ? mix(palette.title, WHITE, 0.45) : palette.title, spacing: 2, maxWidth });
    if (this.mission.desc) infoGlyph(p, { x: 240 + w / 2 + 22, y: 104 }, k.dim);

    const down = this.isPressed(this.runHit);
    p.disc(RUN_C, RUN_R, down ? mix(k.coneBg, this.accent, 0.35) : k.coneBg, 255, 4, down ? tint(this.accent) : this.accent);
    playSymbol(ctx, RUN_C.x + 4, RUN_C.y - 12, this.accent, 22);
    drawText(ctx, 'RUN', RUN_C.x + 2, RUN_C.y + 40, { size: 20, color: k.text, spacing: 4 });

    const s = linkStatus(this.robot)(this.accent);
    drawText(ctx, s.text, 240, 404, { size: 20, color: s.color, maxWidth: 360 });
  }
}

// ---------------------------------------------------------------------------
// RunWindow: the generic run screen
// ---------------------------------------------------------------------------

const LINK_TIMEOUT_MS = 1500;

export class RunWindow extends Window {
  // options: {category, sends (false: a demo), hint}
  constructor(robot, mission, accent, options = {}) {
    super(mission);
    this.robot = robot;
    this.accent = accent;
    this.options = { category: '', sends: true, hint: '', ...options };
    this.paused = true;
    this.runMs = 0;
    this.runningSince = 0;
  }

  build() {
    this.addHit({ screen: true, onTap: () => this.togglePause() });
  }

  onActivate() {
    this.paused = true;
    this.runMs = 0;
    this.runningSince = 0;
    if (this.options.sends) {
      const extra = { mission_name: this.name };
      if (this.options.category) extra.cat = this.options.category;
      this.robot.sendType('MISSION-STARTED', extra);
    }
    this.nav.setScreensaverEnabled(false);
    this.every(200, () => {});
    if (this.options.sends) {
      camera().missionOpened(this.robot, this.name);
      song().missionOpened(this.robot, this.name);
    }
  }

  onDeactivate() {
    if (this.options.sends) this.robot.sendType('MISSION-ENDED');
    this.nav.setScreensaverEnabled(true);
    camera().missionClosed();
    song().missionClosed();
  }

  elapsedMs() {
    return this.runMs + (this.runningSince ? performance.now() - this.runningSince : 0);
  }

  togglePause() {
    const now = performance.now();
    if (this.paused) {
      this.runningSince = now;
    } else {
      this.runMs += now - this.runningSince;
      this.runningSince = 0;
    }
    this.paused = !this.paused;
    if (this.options.sends) this.robot.sendType('MISSION-STATUS', { paused: this.paused });
    camera().missionRunning(!this.paused);
    song().missionRunning(!this.paused);
    this.invalidate();
  }

  paint(p) {
    const ctx = p.ctx;
    const t = this.robot.telemetry;
    backdrop.paint(ctx, this.accent);

    drawText(ctx, this.paused ? 'PAUSED' : 'RUNNING', 240, 44, { size: 40, color: this.paused ? palette.alert : palette.good, valign: 'top' });
    const s = Math.trunc(this.elapsedMs() / 1000);
    drawText(ctx, `${pad2(s / 60)}:${pad2(s % 60)}`, 240, 92, { size: 28, color: palette.default_text, valign: 'top' });

    let hint = this.options.hint;
    if (!this.options.sends && !hint) hint = 'demo: nothing is sent to the robot';
    if (hint) drawText(ctx, hint, 240, 132, { size: 14, color: palette.warning, valign: 'top', maxWidth: 320 });

    let text = `NAV: ${t.nav || '---'}`;
    if (t.has_target) {
      text += '\n' + (t.target_name ? `Target ${t.target_name}` : 'Target');
      if (t.has_pos) {
        const dx = t.tx - t.x, dy = t.ty - t.y;
        let bearing = (Math.atan2(dx, dy) * 180) / Math.PI;
        if (bearing < 0) bearing += 360;
        text += `: ${Math.hypot(dx, dy).toFixed(1)}m @ ${bearing.toFixed(0)}${DEG_SIGN}`;
      }
    }
    if (t.has_pos) text += `\nPos ${t.x.toFixed(1)}, ${t.y.toFixed(1)}`;
    if (t.has_heading) text += `${t.has_pos ? '   ' : '\n'}Hdg ${t.heading.toFixed(0)}${DEG_SIGN}`;
    if (t.has_obstacle) text += `\nObstacles: ${t.obstacle}`;
    if (t.has_gps) text += `\nGPS ${t.gps_sats} sats, ${['no fix', 'GPS', 'DGPS'][t.gps_fix] ?? '?'}`;
    if (t.state) text += `\n${t.state}`;
    drawText(ctx, text, 240, 254, { size: 28, color: palette.default_text, lineSpace: 4 });

    let link, linkCol;
    const since = this.robot.msSinceHeard();
    if (!this.robot.configured()) {
      ({ text: link } = unlinkedStatus());
      linkCol = palette.alert;
    } else if (since < 0) {
      link = 'waiting for robot...';
      linkCol = palette.warning;
    } else if (since > LINK_TIMEOUT_MS) {
      link = `NO LINK (${Math.trunc(since / 1000)} s)`;
      linkCol = palette.alert;
    } else {
      link = 'link ok';
      linkCol = palette.good;
    }
    drawText(ctx, link, 240, 384 - 11, { size: 20, color: linkCol });

    const urc = urcVolts();
    const volts = t.has_volts ? `Robot ${t.volts.toFixed(1)}V${urc ? '   ' + urc : ''}` : urc;
    if (volts) drawText(ctx, volts, 240, 414 - 11, { size: 20, color: palette.good });
  }
}
