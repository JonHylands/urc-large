// The camera pane: the phone's camera beside the URC's screen while a mission
// runs, to film the run (Android won't split-screen its own camera app).
//
// A run screen calls missionOpened() when it starts (RUN pressed), then
// missionRunning(true / false) as the mission resumes and pauses, and
// missionClosed() when it ends. The pane shows from opened to closed, so it
// stays while the run's pages are swiped. With AUTO ticked (remembered), the
// recording starts or resumes when the mission runs, pauses with it, and stops
// when the mission ends: one file a run. The REC button starts and stops one
// by hand, either way. Closing the mission always stops a recording.
//
// The recording is written to the browser's own storage (OPFS) as it goes, then
// sent to the robot's server (web/urc_web.py, /urc/video) once no mission is
// open: the Pi shares its CPU with the control loop, so never during a run. A
// lost connection carries on where it stopped; the copy here is deleted only
// once the server has it all. Each recording gets a JSON file beside it on the
// server: when each stretch was recorded, at what time in the video, to match
// it to the robot's own logs across pauses. The phone's clock can be seconds
// off the robot's, so when a run screen opens the pane times a few requests to
// the server's clock (/urc/time) and keeps the quickest: the file is named, and
// each stretch given (robot_ms), by the robot's clock.
//
// The camera needs a secure page (HTTPS, or localhost). For a phone on the
// robot's plain HTTP: chrome://flags, "Insecure origins treated as secure",
// add http://<the robot>:8080.

import { Link } from './link.js';
import { setSidePane } from './layout.js';

const BITRATE = 4_000_000;    // about 30 MB a minute: plenty to read a run
const WIDTH = 1280, HEIGHT = 720;
const SLICE_MS = 1000;        // how often the recorder hands over data
const PART = 1024 * 1024;     // upload size per request
const RETRY_MS = 10000;
const AUTO_KEY = 'urc.camera.auto';
const META_PREFIX = 'urc.video.';
const CLOCK_SAMPLES = 6;      // round trips to the robot's clock; the quickest counts
// A recording's name (as urc_web.py takes it): other files in the folder, such as Chrome's .crswap
// while a recording is open, aren't recordings.
const RECORDING = /^[A-Za-z0-9_-]+\.(webm|mp4)$/;

const pad = (n) => String(n).padStart(2, '0');
function stamp(d = new Date()) {
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}_${pad(d.getHours())}-${pad(d.getMinutes())}-${pad(d.getSeconds())}`;
}
const slug = (s) => String(s).toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '') || 'run';
const clock = (ms) => { const s = Math.floor(ms / 1000); return `${pad(Math.floor(s / 60))}:${pad(s % 60)}`; };

function pickMime() {
  if (typeof MediaRecorder === 'undefined') return null;
  for (const m of ['video/mp4;codecs=avc1', 'video/webm;codecs=vp8', 'video/webm']) {
    if (MediaRecorder.isTypeSupported(m)) return m;
  }
  return '';
}

// ---- storage: OPFS where there is one, else memory (lost on reload) ----

const memory = new Map(); // name -> Blob[]
async function opfs() {
  try {
    const root = await navigator.storage?.getDirectory?.();
    if (!root) return null;
    const dir = await root.getDirectoryHandle('urc-videos', { create: true });
    // createWritable is what we need; older browsers lack it.
    return typeof FileSystemFileHandle !== 'undefined' && 'createWritable' in FileSystemFileHandle.prototype ? dir : null;
  } catch {
    return null;
  }
}

async function openWriter(name) {
  const dir = await opfs();
  if (dir) {
    const handle = await dir.getFileHandle(name, { create: true });
    const w = await handle.createWritable();
    return { write: (blob) => w.write(blob), close: () => w.close() };
  }
  memory.set(name, []);
  return { write: async (blob) => memory.get(name).push(blob), close: async () => {} };
}

async function readRecording(name) {
  const dir = await opfs();
  if (dir) {
    try { return await (await dir.getFileHandle(name)).getFile(); } catch { /* not there */ }
  }
  return memory.has(name) ? new Blob(memory.get(name)) : null;
}

async function removeRecording(name) {
  memory.delete(name);
  localStorage.removeItem(META_PREFIX + name);
  const dir = await opfs();
  if (dir) await dir.removeEntry(name).catch(() => {});
}

// Recordings finished but not yet on the server: their details are in localStorage.
function pending() {
  const names = [];
  for (let i = 0; i < localStorage.length; i++) {
    const key = localStorage.key(i);
    if (key.startsWith(META_PREFIX) && RECORDING.test(key.slice(META_PREFIX.length))) names.push(key.slice(META_PREFIX.length));
  }
  return names.sort();
}

// ---- the pane ----

const STYLE = `
#camera-pane { position: fixed; display: none; overflow: hidden; border-radius: 18px; background: #111;
  z-index: 2; font: 500 15px Montserrat, sans-serif; color: #eee; touch-action: manipulation; }
#camera-pane video { width: 100%; height: 100%; object-fit: cover; display: block; background: #000; }
#camera-pane .bar { position: absolute; left: 0; right: 0; bottom: 0; display: flex; align-items: center;
  justify-content: space-between; padding: 10px 14px; background: linear-gradient(transparent, rgba(0,0,0,.75)); }
#camera-pane .badge { position: absolute; left: 12px; top: 10px; padding: 3px 9px; border-radius: 9px;
  background: rgba(0,0,0,.55); font-size: 14px; }
#camera-pane .badge.rec { color: #ff5252; }
#camera-pane .badge.paused { color: #ffb74d; }
#camera-pane label { display: flex; align-items: center; gap: 8px; font-size: 16px; }
#camera-pane input { width: 22px; height: 22px; accent-color: #2196f3; }
#camera-pane button { font: inherit; font-size: 16px; color: #fff; background: #c62828; border: 0;
  border-radius: 20px; padding: 8px 18px; min-width: 88px; }
#camera-pane button.stop { background: #555; }
#camera-pane .message { position: absolute; inset: 0; display: none; align-items: center; justify-content: center;
  padding: 24px; text-align: center; line-height: 1.4; font-size: 14px; color: #ffb74d; }
#camera-toast { position: fixed; left: 50%; bottom: 14px; transform: translateX(-50%); display: none; z-index: 3;
  padding: 6px 14px; border-radius: 12px; background: rgba(40,40,40,.85); color: #ddd;
  font: 500 13px Montserrat, sans-serif; white-space: nowrap; }
`;

class CameraPane {
  constructor() {
    this.session = null;      // {robot, mission} while a mission is open
    this.running = false;     // the mission is running (not paused)
    this.stream = null;
    this.rec = null;          // the recording in progress
    this.uploading = false;
    this.wakeLock = null;
    this.auto = localStorage.getItem(AUTO_KEY) === '1';
    this.clock = null;        // {offset_ms: robot clock minus the phone's, rtt_ms, samples}
    this.built = false;
    setInterval(() => this.tick(), 500);
    setTimeout(() => this.uploadAll(), 3000);   // anything left from before a reload
    document.addEventListener('visibilitychange', () => {
      if (document.visibilityState === 'visible' && this.session) this.keepAwake();
    });
  }

  build() {
    if (this.built) return;
    this.built = true;
    const style = document.createElement('style');
    style.textContent = STYLE;
    document.head.appendChild(style);
    this.el = document.createElement('div');
    this.el.id = 'camera-pane';
    this.el.innerHTML = `<video muted playsinline autoplay></video><div class="badge"></div>
      <div class="message"></div>
      <div class="bar"><label><input type="checkbox"> AUTO</label><button>REC</button></div>`;
    document.body.appendChild(this.el);
    this.video = this.el.querySelector('video');
    this.badge = this.el.querySelector('.badge');
    this.message = this.el.querySelector('.message');
    this.checkbox = this.el.querySelector('input');
    this.button = this.el.querySelector('button');
    this.checkbox.checked = this.auto;
    this.checkbox.addEventListener('change', () => {
      this.auto = this.checkbox.checked;
      localStorage.setItem(AUTO_KEY, this.auto ? '1' : '0');
      console.log(`camera: auto ${this.auto ? 'on' : 'off'}`);
      if (this.auto && this.running && !this.rec) this.start();
    });
    this.button.addEventListener('click', () => (this.rec ? this.stop() : this.start()));
    this.toast = document.createElement('div');
    this.toast.id = 'camera-toast';
    document.body.appendChild(this.toast);
  }

  // ---- what the run screens call ----

  missionOpened(robot, mission) {
    this.build();
    this.session = { robot: robot?.name || '', mission };
    this.running = false;
    this.el.style.display = 'block';
    setSidePane(this.el);
    this.startCamera();
    this.keepAwake();
    this.measureClock();
  }

  // The robot's clock minus the phone's, from the quickest of a few round trips (its error is at
  // most half that trip). Before RUN is pressed, so never while the robot walks.
  async measureClock() {
    let best = null;
    for (let i = 0; i < CLOCK_SAMPLES; i++) {
      try {
        const t0 = performance.now(), w0 = Date.now();
        const res = await fetch(`${Link.get().base}/urc/time?t=${i}`, { cache: 'no-store' });
        const { ms } = await res.json();
        const rtt = performance.now() - t0;
        if (!best || rtt < best.rtt_ms) best = { offset_ms: Math.round(ms - (w0 + rtt / 2)), rtt_ms: Math.round(rtt) };
      } catch { /* an older server, or no link: keep what we had */ }
    }
    if (!best) return;
    this.clock = { ...best, samples: CLOCK_SAMPLES, measured_ms: Date.now() };
    console.log(`camera: robot clock ${best.offset_ms >= 0 ? '+' : ''}${best.offset_ms} ms from the phone's (\u00b1${Math.ceil(best.rtt_ms / 2)} ms)`);
  }

  robotNow() { return Date.now() + (this.clock?.offset_ms || 0); }

  missionRunning(on) {
    if (!this.session) return;
    this.running = on;
    if (!this.auto) return;
    if (on) this.rec ? this.resume() : this.start();
    else this.pause();
  }

  async missionClosed() {
    if (!this.session) return;
    this.session = null;
    this.running = false;
    await this.stop();
    this.el.style.display = 'none';
    setSidePane(null);
    this.stopCamera();
    this.wakeLock?.release().catch(() => {});
    this.wakeLock = null;
    this.uploadAll();
  }

  // ---- camera ----

  async startCamera() {
    if (this.stream) return;
    this.showMessage('');
    if (!window.isSecureContext || !navigator.mediaDevices?.getUserMedia) {
      this.showMessage(`The camera needs a secure page. In Chrome: chrome://flags, "Insecure origins treated as secure", add ${location.origin}`);
      return;
    }
    try {
      this.stream = await navigator.mediaDevices.getUserMedia({
        audio: false,
        video: { facingMode: { ideal: 'environment' }, width: { ideal: WIDTH }, height: { ideal: HEIGHT }, frameRate: { ideal: 30 } },
      });
      if (!this.session) { this.stopCamera(); return; }   // closed while asking
      this.video.srcObject = this.stream;
      const s = this.stream.getVideoTracks()[0]?.getSettings() || {};
      console.log(`camera: ${s.width}x${s.height} at ${s.frameRate} fps`);
      if (this.auto && this.running && !this.rec) this.start();
    } catch (e) {
      this.showMessage(`No camera: ${e.message || e.name}`);
      console.warn(`camera: ${e.name}: ${e.message}`);
    }
  }

  stopCamera() {
    for (const t of this.stream?.getTracks() || []) t.stop();
    this.stream = null;
    if (this.video) this.video.srcObject = null;
  }

  async keepAwake() {
    try { this.wakeLock = await navigator.wakeLock?.request('screen'); } catch { /* not allowed: fine */ }
  }

  showMessage(text) {
    if (!this.message) return;
    this.message.textContent = text;
    this.message.style.display = text ? 'flex' : 'none';
  }

  // ---- recording ----

  async start() {
    if (this.rec || !this.stream || !this.session) return;
    const mime = pickMime();
    if (mime === null) { this.showMessage('This browser cannot record video.'); return; }
    const ext = mime.startsWith('video/mp4') ? '.mp4' : '.webm';
    const name = `${stamp(new Date(this.robotNow()))}_${slug(this.session.mission)}${ext}`;
    const rec = {
      name, mime, robot: this.session.robot, mission: this.session.mission,
      writes: Promise.resolve(), segments: [], recordedMs: 0, since: 0, bytes: 0, stopped: null,
    };
    this.rec = rec;
    try {
      rec.writer = await openWriter(name);
    } catch (e) {
      this.rec = null;
      this.showMessage(`Can't store the recording: ${e.message || e.name}`);
      return;
    }
    const recorder = new MediaRecorder(this.stream, { mimeType: mime || undefined, videoBitsPerSecond: BITRATE });
    rec.recorder = recorder;
    recorder.ondataavailable = (e) => {
      if (!e.data.size) return;
      rec.bytes += e.data.size;
      rec.writes = rec.writes.then(() => rec.writer.write(e.data)).catch((err) => console.error(`camera: write failed: ${err}`));
    };
    rec.stopped = new Promise((resolve) => { recorder.onstop = resolve; });
    recorder.start(SLICE_MS);
    this.segment(rec);
    console.log(`camera: recording ${name} (${mime || 'default'})`);
    this.update();
  }

  segment(rec) {
    rec.segments.push({ wall_ms: Date.now(), video_s: Math.round(rec.recordedMs) / 1000 });
    rec.since = performance.now();
  }

  pause() {
    const rec = this.rec;
    if (!rec || rec.recorder.state !== 'recording') return;
    rec.recorder.pause();
    rec.recordedMs += performance.now() - rec.since;
    rec.since = 0;
    this.update();
  }

  resume() {
    const rec = this.rec;
    if (!rec || rec.recorder.state !== 'paused') return;
    rec.recorder.resume();
    this.segment(rec);
    this.update();
  }

  async stop() {
    const rec = this.rec;
    if (!rec) return;
    this.rec = null;
    if (rec.since) rec.recordedMs += performance.now() - rec.since;
    if (rec.recorder.state !== 'inactive') rec.recorder.stop();
    await rec.stopped;
    await rec.writes;
    await rec.writer.close().catch(() => {});
    const meta = {
      name: rec.name, robot: rec.robot, mission: rec.mission,
      mime: rec.mime, bitrate: BITRATE, seconds: Math.round(rec.recordedMs) / 1000, bytes: rec.bytes,
      // wall_ms is the phone's clock; robot_ms the robot's (Unix ms; a cycle log's header start), when clock is known.
      clock: this.clock,
      segments: rec.segments.map((g) => (this.clock ? { ...g, robot_ms: g.wall_ms + this.clock.offset_ms } : g)),
      camera: this.stream?.getVideoTracks()[0]?.getSettings() || null,
      user_agent: navigator.userAgent,
    };
    localStorage.setItem(META_PREFIX + rec.name, JSON.stringify(meta));
    console.log(`camera: ${rec.name}: ${meta.seconds} s, ${(rec.bytes / 1e6).toFixed(1)} MB`);
    this.update();
    if (!this.session) this.uploadAll();
  }

  // ---- upload ----

  async uploadAll() {
    if (this.uploading) return;
    this.uploading = true;
    try {
      await this.recover();
      for (const name of pending()) {
        if (this.session) break;            // a mission opened: carry on after it
        if (!(await this.upload(name))) { setTimeout(() => this.uploadAll(), RETRY_MS); break; }
      }
    } finally {
      this.uploading = false;
      this.update();
    }
  }

  // A recording cut short (the page reloaded or crashed while recording) has no details: send it anyway.
  async recover() {
    const dir = await opfs();
    if (!dir || !dir.keys) return;
    for await (const name of dir.keys()) {
      if (!RECORDING.test(name) || name === this.rec?.name || localStorage.getItem(META_PREFIX + name) !== null) continue;
      localStorage.setItem(META_PREFIX + name, JSON.stringify({ name, recovered: true, segments: [] }));
      console.warn(`camera: ${name} was cut short; sending what there is`);
    }
  }

  // True when done with this one (sent, or nothing to send); false to try again later.
  async upload(name) {
    const base = Link.get().base;
    const url = `${base}/urc/video?name=${encodeURIComponent(name)}`;
    const file = await readRecording(name);
    if (!file) { await removeRecording(name); return true; }
    try {
      let status = await (await fetch(url)).json();
      let size = status.size;
      while (!status.done && size < file.size) {
        if (this.session) return true;
        this.say(`video: sending ${Math.floor((100 * size) / file.size)}% of ${(file.size / 1e6).toFixed(0)} MB`);
        const res = await fetch(`${url}&offset=${size}`, { method: 'POST', body: file.slice(size, size + PART) });
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        status = await res.json();
        if (status.size <= size && !status.done) throw new Error('the server took nothing');
        size = status.size;
      }
      const meta = localStorage.getItem(META_PREFIX + name) || '{}';
      status = await (await fetch(`${url}&done=1`, { method: 'POST', body: meta })).json();
      if (!status.done || status.size !== file.size) throw new Error(`the server has ${status.size} of ${file.size} bytes`);
      await removeRecording(name);
      console.log(`camera: ${name} is on the robot (${(file.size / 1e6).toFixed(1)} MB)`);
      this.say(`video saved on ${Link.get().robotName || 'the robot'}`, 4000);
      return true;
    } catch (e) {
      this.say(`video: not sent yet (${e.message}); trying again`, 4000);
      console.warn(`camera: upload of ${name}: ${e.message}`);
      return false;
    }
  }

  say(text, ms = 0) {
    if (!this.toast) this.build();
    this.toast.textContent = text;
    this.toast.style.display = 'block';
    clearTimeout(this.toastTimer);
    if (ms) this.toastTimer = setTimeout(() => { this.toast.style.display = 'none'; }, ms);
  }

  // ---- display ----

  tick() {
    if (this.rec) this.update();
  }

  update() {
    if (!this.built) return;
    const rec = this.rec;
    if (rec) {
      const ms = rec.recordedMs + (rec.since ? performance.now() - rec.since : 0);
      const paused = rec.recorder.state === 'paused';
      this.badge.textContent = `${paused ? 'PAUSED' : '\u25CF REC'} ${clock(ms)}  ${(rec.bytes / 1e6).toFixed(0)} MB`;
      this.badge.className = `badge ${paused ? 'paused' : 'rec'}`;
      this.badge.style.display = 'block';
    } else {
      this.badge.style.display = 'none';
    }
    this.button.textContent = rec ? 'STOP' : 'REC';
    this.button.className = rec ? 'stop' : '';
  }
}

let pane = null;
export function camera() {
  if (!pane) pane = new CameraPane();
  return pane;
}
