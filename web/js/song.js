// A song to go with a mission (Roz's dances): the phone plays it in step with the robot.
//
// songs/songs.json (beside index.html) names the missions that have one:
//
//   {"I'm Roz": {"file": "ImRoz.mp3", "offset_ms": 0}}
//
// offset_ms moves the song against the robot: + plays it later (the robot's moves come earlier
// against the music: for a robot that looks late), - starts it that far in (a robot that looks
// early). Edit it in the robot's copy (~/urc-web/songs/songs.json) and reload the page.
//
// A run screen calls missionOpened() when it starts (RUN pressed: the song is fetched and
// decoded then, so it starts without a gap), missionRunning(true / false) as the mission
// resumes and pauses, and missionClosed() when it ends: the same calls as the camera pane.
// The song starts on the tap that resumes the mission, the same moment the robot is told
// (MISSION-STATUS), and pauses where the robot pauses: the robot's dance counts its time from
// the resume, so both stay on the beat. Web Audio, not an <audio> element: it starts the
// moment it's asked (a tap is what lets a page play sound at all).

const MANIFEST = 'songs/songs.json';

class SongPlayer {
  constructor() {
    this.ctx = null;
    this.buffer = null;
    this.source = null;
    this.offset = 0;        // seconds into the song when it last paused
    this.startedAt = 0;     // ctx.currentTime at which the song's start played (or would have)
    this.offsetMs = 0;      // songs.json's offset_ms for this mission's song
    this.mission = null;
    this.loading = null;
  }

  async missionOpened(robot, mission) {
    this.stop();
    this.mission = mission;
    this.buffer = null;
    this.offset = 0;
    const loading = this.loading = (async () => {
      const res = await fetch(MANIFEST, { cache: 'no-store' });
      if (!res.ok) return null;
      const entry = (await res.json())[mission];
      if (!entry) return null;
      this.offsetMs = Number(entry.offset_ms) || 0;
      const song = await fetch(`songs/${entry.file}`);
      if (!song.ok) throw new Error(`songs/${entry.file}: ${song.status}`);
      const data = await song.arrayBuffer();
      if (!this.ctx) this.ctx = new (window.AudioContext || window.webkitAudioContext)();
      return await this.ctx.decodeAudioData(data);
    })().catch((e) => { console.warn(`song for '${mission}': ${e.message || e}`); return null; });
    const buffer = await loading;
    if (this.loading === loading) {
      this.buffer = buffer;
      if (buffer) console.log(`song for '${mission}' ready: ${buffer.duration.toFixed(1)} s`);
    }
  }

  missionRunning(on) {
    if (!on) {
      if (this.source) this.offset = Math.max(0, this.ctx.currentTime - this.startedAt);
      this.stop();
      return;
    }
    if (!this.buffer || this.offset >= this.buffer.duration) return;
    if (this.ctx.state === 'suspended') this.ctx.resume();   // this call is in the tap
    const source = this.ctx.createBufferSource();
    source.buffer = this.buffer;
    source.connect(this.ctx.destination);
    const now = this.ctx.currentTime;
    if (this.offset === 0 && this.offsetMs > 0) {          // the first start, the song held back
      this.startedAt = now + this.offsetMs / 1000;
      source.start(this.startedAt, 0);
    } else {
      const from = this.offset === 0 ? Math.max(0, -this.offsetMs / 1000) : this.offset;
      this.startedAt = now - from;
      source.start(0, from);
    }
    this.source = source;
  }

  missionClosed() {
    this.stop();
    this.mission = null;
    this.buffer = null;
    this.loading = null;
    this.offset = 0;
  }

  stop() {
    if (this.source) {
      try { this.source.stop(); } catch (e) { /* already stopped */ }
      this.source.disconnect();
      this.source = null;
    }
  }
}

let player = null;

export function song() {
  if (!player) player = new SongPlayer();
  return player;
}
