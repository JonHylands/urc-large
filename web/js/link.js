// The link to the robot: components/comms in JavaScript.
//
// The URC proper talks ESP-NOW to the robot's bridge. The web URC talks to
// the robot's computer directly, through the small server it runs
// (web/urc_web.py, also used by tools/robot_sim.py --web): the same JSON
// packets, robot -> URC as Server-Sent Events on /urc/events, URC -> robot
// as POSTs to /urc/send. The server says which robot it is in its first
// event ("hello"); every other robot in the list has no link.
//
// Packets: components/comms/include/comms/link.h and missions.h.

const ONLINE_MS = 1500;
const MISSIONS_TIMEOUT_MS = 2000;
const SEND_RETRY_MS = 5000;

export const LoadState = { Unasked: 0, Loading: 1, Ready: 2, Failed: 3 };

function num(v) { return typeof v === 'number' && Number.isFinite(v); }
function point(v) { return Array.isArray(v) && v.length >= 2 && num(v[0]) && num(v[1]); }

export class Telemetry {
  constructor() {
    this.has_volts = false; this.volts = 0;
    this.has_heading = false; this.heading = 0;
    this.has_pos = false; this.x = 0; this.y = 0;
    this.has_target = false; this.tx = 0; this.ty = 0;
    this.target_name = '';
    this.nav = '';
    this.state = '';
    this.has_obstacle = false; this.obstacle = '';   // as text: a count (the Crawler) or Roz's text
    this.has_gps = false; this.gps_sats = 0; this.gps_fix = 0;
    this.has_pid = false; this.pid_p = 0; this.pid_i = 0; this.pid_d = 0;
    this.has_ranges = false; this.ranges = [0, 0, 0, 0, 0];
    this.has_attitude = false; this.pitch = 0; this.roll = 0;
    this.has_hottest = false; this.hottest_c = 0; this.hottest_id = 0;
    this.power = '';
    this.has_loop = false; this.loop_ms = 0;
  }

  apply(p) {
    if (num(p.rv)) { this.has_volts = true; this.volts = p.rv; }
    if (num(p.heading)) { this.has_heading = true; this.heading = p.heading; }
    if (point(p.pos)) { this.has_pos = true; [this.x, this.y] = p.pos; }
    if (point(p.t_pos)) { this.has_target = true; [this.tx, this.ty] = p.t_pos; }
    if (typeof p.t_name === 'string') this.target_name = p.t_name;
    if (typeof p.nav === 'string') this.nav = p.nav;
    if (typeof p.state === 'string') this.state = p.state;
    if (typeof p.obstacle === 'string') { this.has_obstacle = true; this.obstacle = p.obstacle; }
    else if (num(p.obstacle)) { this.has_obstacle = true; this.obstacle = String(Math.trunc(p.obstacle)); }
    if (num(p.gps_sc)) { this.has_gps = true; this.gps_sats = Math.trunc(p.gps_sc); }
    if (num(p.gps_sf)) { this.has_gps = true; this.gps_fix = Math.trunc(p.gps_sf); }
    if (Array.isArray(p.rng) && p.rng.length >= 5 && p.rng.slice(0, 5).every(num)) {
      this.has_ranges = true; this.ranges = p.rng.slice(0, 5);
    }
    if (point(p.att)) { this.has_attitude = true; [this.pitch, this.roll] = p.att; }
    if (point(p.ht)) { this.has_hottest = true; this.hottest_c = p.ht[0]; this.hottest_id = Math.trunc(p.ht[1]); }
    if (typeof p.ps === 'string') this.power = p.ps;
    if (num(p.lt)) { this.has_loop = true; this.loop_ms = p.lt; }
    if (num(p.pid_p) && num(p.pid_i) && num(p.pid_d)) {
      this.has_pid = true; this.pid_p = p.pid_p; this.pid_i = p.pid_i; this.pid_d = p.pid_d;
    }
  }
}

export class CalibStatus {
  constructor(seq = 0) {
    this.active = false; this.progress = 0; this.quality = -1; this.msg = '';
    this.ready = false; this.saved = false; this.seq = seq;
  }
}

function parseAccent(v) {
  if (num(v)) return Math.trunc(v) & 0xffffff;
  if (typeof v !== 'string') return undefined;
  const s = v.replace(/^#/, '');
  return /^[0-9a-fA-F]{6}$/.test(s) ? parseInt(s, 16) : undefined;
}

export class MissionCatalog {
  constructor() {
    this.state = LoadState.Unasked;
    this.askedAt = 0;
    this.categories = [];
    this.version = 0;
  }

  find(name) { return this.categories.find((c) => c.name === name) || null; }

  asked(now) { this.state = LoadState.Loading; this.askedAt = now; this.version++; }

  askedCategory(name, now) {
    const c = this.find(name);
    if (c) { c.state = LoadState.Loading; c.askedAt = now; this.version++; }
  }

  expire(now) {
    if (this.state === LoadState.Loading && now - this.askedAt > MISSIONS_TIMEOUT_MS) {
      this.state = LoadState.Failed; this.version++;
    }
    for (const c of this.categories) {
      if (c.state === LoadState.Loading && now - c.askedAt > MISSIONS_TIMEOUT_MS) {
        c.state = LoadState.Failed; this.version++;
      }
    }
  }

  apply(p) {
    if (p.type === 'categories') {
      if (!Array.isArray(p.list)) return true;
      const cats = [];
      for (const item of p.list) {
        if (!item || typeof item.name !== 'string' || !item.name) continue;
        const accent = parseAccent(item.accent);
        const c = {
          name: item.name, desc: typeof item.desc === 'string' ? item.desc : '',
          has_accent: accent !== undefined, accent: accent ?? 0,
          count: num(item.count) ? Math.trunc(item.count) : 0,
          state: LoadState.Unasked, askedAt: 0, missions: [],
        };
        const old = this.find(c.name);
        if (old && old.state === LoadState.Ready) { c.missions = old.missions; c.state = LoadState.Ready; }
        cats.push(c);
      }
      this.categories = cats;
      this.state = LoadState.Ready;
      this.version++;
      return true;
    }
    if (p.type === 'missions') {
      if (typeof p.cat !== 'string' || !p.cat || !Array.isArray(p.list)) return true;
      let c = this.find(p.cat);
      if (!c) {
        c = { name: p.cat, desc: '', has_accent: false, accent: 0, count: 0, state: LoadState.Unasked, askedAt: 0, missions: [] };
        this.categories.push(c);
      }
      c.missions = [];
      for (const item of p.list) {
        if (!item || typeof item.name !== 'string' || !item.name) continue;
        c.missions.push({
          name: item.name,
          screen: typeof item.screen === 'string' ? item.screen : '',
          desc: typeof item.desc === 'string' ? item.desc : '',
          steps: Array.isArray(item.steps) ? item.steps.filter((s) => typeof s === 'string') : [],
        });
      }
      c.count = c.missions.length;
      c.state = LoadState.Ready;
      this.version++;
      return true;
    }
    return false;
  }
}

export class Robot {
  constructor(name, link) {
    this.name = name;
    this.link = link;
    this.t = new Telemetry();
    this.lastRx = 0;
    this.packets = 0;
    this.missions = new MissionCatalog();
    this.calib = new CalibStatus();
    // Which URC controls the robot (main/ui/control_overlay.h, Roz's control.py).
    this.saysHello = false;
    this.controlAt = 0;
    this.controlMine = false;
    this.controllerName = '';
    this.controlAsked = false;
    this.controlRefusals = 0;
    this.controlRequests = 0;
    this.requesterName = '';
    this.requestUrc = '';
    this.telemetryAt = 0;
    this.busyAt = 0;
    this.busyMission = '';
  }

  // 'unknown' (not said lately: act as if this URC has control), 'mine' or 'other'.
  control() {
    if (!this.controlAt || performance.now() - this.controlAt > 6000) return 'unknown';
    return this.controlMine ? 'mine' : 'other';
  }

  // Running a mission, as far as we can tell: telemetry in the last 2 s, or "busy" lately.
  inMission() {
    const now = performance.now();
    return (this.telemetryAt && now - this.telemetryAt < 2000) || (this.busyAt && now - this.busyAt < 15000);
  }

  requestControl() {
    if (this.sendType('CONTROL-REQUEST', { name: this.link.ownName })) this.controlAsked = true;
  }

  answerControl(allow) {
    if (!this.requestUrc) return;
    this.sendType('CONTROL-ANSWER', { for: this.requestUrc, allow });
    this.requestUrc = '';
  }

  get telemetry() { return this.t; }
  clearTelemetry() { this.t = new Telemetry(); }

  // Whether this robot is the one at the other end of the link (the URC: has a MAC).
  configured() { return this.link.robotName === this.name; }

  msSinceHeard() { return this.lastRx ? performance.now() - this.lastRx : -1; }
  online(within = ONLINE_MS) { const s = this.msSinceHeard(); return s >= 0 && s <= within; }

  resetCalib() { this.calib = new CalibStatus(this.calib.seq + 1); }

  send(packet) {
    if (!this.configured()) return false;
    return this.link.send(packet);
  }

  sendType(type, extra = {}) {
    if (type === 'MISSION-ENDED') this.telemetryAt = this.busyAt = 0;
    return this.send({ type, ...extra });
  }

  requestCategories() {
    if (this.sendType('MISSION-CATEGORIES')) this.missions.asked(performance.now());
  }

  requestMissions(cat) {
    if (this.sendType('MISSION-LIST', { cat })) this.missions.askedCategory(cat, performance.now());
  }

  apply(p) {
    this.lastRx = performance.now();
    this.packets++;
    if (typeof p.type !== 'string') this.telemetryAt = this.lastRx;
    if (typeof p.type === 'string') {
      if (this.missions.apply(p)) return;
      if (p.type === 'busy') {
        this.busyAt = this.lastRx;
        this.busyMission = typeof p.mission === 'string' ? p.mission : '';
        return;
      }
      if (p.type === 'sensors') this.busyAt = 0;
      if (p.type === 'control') {
        this.controlAt = this.lastRx;
        this.controlMine = !!p.you;
        if (typeof p.by === 'string') this.controllerName = p.by;
        if (p.denied) this.controlRefusals++;
        this.controlAsked = !!p.asking || (this.controlAsked && !p.you && !p.denied);
        return;
      }
      if (p.type === 'control-request') {
        this.requestUrc = typeof p.urc === 'string' ? p.urc : '';
        this.requesterName = (typeof p.name === 'string' && p.name) || this.requestUrc;
        if (this.requestUrc) this.controlRequests++;
        return;
      }
      if (p.type === 'calib') {
        const c = this.calib;
        c.active = true;
        c.seq++;
        if (num(p.p)) c.progress = Math.trunc(p.p);
        if (num(p.q)) c.quality = Math.trunc(p.q);
        if (typeof p.msg === 'string') c.msg = p.msg;
        if (p.ready !== undefined) c.ready = !!p.ready;
        if (p.saved !== undefined) c.saved = !!p.saved;
        return;
      }
    }
    this.t.apply(p);
  }
}

export class Link {
  static get() {
    if (!Link.instance) Link.instance = new Link();
    return Link.instance;
  }

  constructor() {
    this.robots = [];
    this.listeners = new Map();
    this.nextListener = 1;
    this.robotName = '';   // from the server's hello
    this.connected = false;
    this.source = null;
    this.base = '';
    this.rx = 0;
    this.tx = 0;
    this.txFailed = 0;
    this.connectedAt = 0;
    this.outbox = [];
    this.sending = false;
    this.onState = null;   // called when connected/robotName change
    // This page's id: the server tags our packets with it, and Roz sends us ours.
    this.pageId = Math.random().toString(36).slice(2, 10);
    this.ownName = 'web URC ' + this.pageId.slice(0, 4);
    setInterval(() => {
      const now = performance.now();
      for (const r of this.robots) r.missions.expire(now);
    }, 200);
    // HELLO every 2 s to robots that want it: keeps control, and asks who has it.
    setInterval(() => {
      for (const r of this.robots) if (r.saysHello && r.configured() && this.connected) r.sendType('HELLO', { name: this.ownName });
    }, 2000);
  }

  addRobot(name) {
    const r = new Robot(name, this);
    this.robots.push(r);
    return r;
  }

  find(name) { return this.robots.find((r) => r.name === name) || null; }

  // Connect to the robot's server at `base` ('' = the server this page came from).
  start(base = '') {
    this.base = base.replace(/\/$/, '');
    this.open();
  }

  open() {
    if (this.source) this.source.close();
    const src = new EventSource(this.base + '/urc/events?urc=' + this.pageId);
    this.source = src;
    src.addEventListener('hello', (e) => {
      let hello = {};
      try { hello = JSON.parse(e.data); } catch { /* ignore */ }
      this.robotName = String(hello.robot || '').toUpperCase();
      this.connected = true;
      this.connectedAt = performance.now();
      console.log(`linked to ${this.robotName} (${hello.server || 'server'})`);
      // The phone's clock, for a robot with no network time (on its own access point): the robot
      // uses it only if its clock isn't synced. Older servers answer 404, which doesn't matter.
      fetch(this.base + '/urc/clock', { method: 'POST', body: JSON.stringify({ ms: Date.now() }) }).catch(() => {});
      this.onState?.();
    });
    src.onmessage = (e) => {
      let p;
      try { p = JSON.parse(e.data); } catch { return; }
      if (!p || typeof p !== 'object') return;
      this.inject(this.robotName, p);
    };
    src.onerror = () => {
      if (this.connected) console.warn('link lost; reconnecting');
      this.connected = false;
      this.onState?.();
      // EventSource reconnects by itself, unless the server refused outright.
      if (src.readyState === EventSource.CLOSED) setTimeout(() => this.source === src && this.open(), 2000);
    };
  }

  // A packet from `robot`, as if it had come over the link (also for testing).
  inject(robot, p) {
    const r = this.find(robot);
    if (!r) return false;
    this.rx++;
    r.apply(p);
    for (const fn of this.listeners.values()) fn(r, p);
    return true;
  }

  // Packets go out one at a time, in order. A POST doesn't need the event
  // stream, so they're sent even while it's reconnecting (phones drop it when
  // they doze); one that fails is tried again for up to SEND_RETRY_MS.
  send(packet) {
    if (!this.robotName) {
      this.txFailed++;
      return false;
    }
    this.outbox.push({ packet, at: performance.now() });
    this.pump();
    return true;
  }

  async pump() {
    if (this.sending) return;
    this.sending = true;
    while (this.outbox.length) {
      const item = this.outbox[0];
      let ok = false;
      try {
        const res = await fetch(this.base + '/urc/send?urc=' + this.pageId, {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(item.packet),
        });
        ok = res.ok;
      } catch { /* the network: try again */ }
      if (ok) {
        this.tx++;
        this.outbox.shift();
        if (item.packet.type && item.packet.type !== 'HELLO') console.log(`sent ${item.packet.type}${performance.now() - item.at > 1000 ? ` (after ${((performance.now() - item.at) / 1000).toFixed(1)} s)` : ''}`);
      } else if (performance.now() - item.at > SEND_RETRY_MS) {
        this.txFailed++;
        this.outbox.shift();
        console.warn(`not sent (no answer for ${SEND_RETRY_MS / 1000} s): ${JSON.stringify(item.packet)}`);
      } else {
        await new Promise((r) => setTimeout(r, 300));
      }
    }
    this.sending = false;
  }

  // A line for the robot's log: what the page saw (errors, warnings).
  report(text) {
    fetch(this.base + '/urc/log', { method: 'POST', body: String(text).slice(0, 2000) }).catch(() => {});
  }

  subscribe(fn) {
    const id = this.nextListener++;
    this.listeners.set(id, fn);
    return id;
  }

  unsubscribe(id) { this.listeners.delete(id); }
}
