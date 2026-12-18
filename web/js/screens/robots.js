// The robot chain (main/robots.cpp, main/ui/screens/robot_windows.cpp): a
// photo page per robot; tap it for the robot's menu, a chain of cards.

import { Window, WindowChain, Navigator } from '../nav.js';
import { drawText, drawPill, BLACK } from '../draw.js';
import { palette } from '../theme.js';
import { Link } from '../link.js';
import * as backdrop from '../backdrop.js';
import * as images from '../images.js';
import { topdown } from '../roz_geom.js';
import { makeCardChain, radar, servoRing, power, response, gauge, linkStatus, hottestStatus, todoStatus } from './cards.js';
import { MissionMenu } from './missions.js';
import { makeRozSensors, makeRozServos } from './roz_sensors.js';
import { makeRozPower } from './roz_power.js';
import { controlGate, watchControlRequests } from './control.js';

const BADGE = 260;

export class RobotWindow extends Window {
  constructor(name, photo, accent, menu, onOpen) {
    super(name);
    this.photo = photo;
    this.accent = accent;
    this.onOpen = onOpen;
    this.menu = menu.length ? makeCardChain(`${name} menu`, name, accent, menu) : null;
  }

  build() {
    if (!this.menu) return;
    this.target = this.addHit({
      ...(this.photo ? { screen: true } : { circle: [240, 240, BADGE / 2] }),
      onTap: () => {
        this.onOpen?.();
        this.nav.push(this.menu);
      },
    });
  }

  paint(p) {
    const ctx = p.ctx;
    const pressed = this.target && this.isPressed(this.target);
    if (this.photo && this.photo.ready) {
      backdrop.plain(ctx);
      p.image(this.photo, { x: 240, y: 240 });
      if (pressed) p.rect(0, 0, 480, 480, { fill: BLACK, opa: 102 });
      drawPill(ctx, this.name, 240, 395, { size: 28, color: palette.title, bg: BLACK, bgOpa: 153, padH: 18, padV: 6, radius: 18 });
      return;
    }
    // No photo: a tinted disc with the robot's name, on the backdrop.
    backdrop.paint(ctx, this.accent);
    p.disc({ x: 240, y: 240 }, BADGE / 2, this.accent, pressed ? 153 : 76, 4, this.accent);
    drawText(ctx, this.name, 240, 240, { size: 40, color: palette.title });
    drawText(ctx, this.menu ? 'tap for menu' : 'no menu yet', 240, 240 + BADGE / 2 + 28, { size: 20, color: palette.default_text });
  }
}

// The robots and their menus, as on the URC.
export function buildRobotChain() {
  const link = Link.get();
  const crawler = link.addRobot('CRAWLER');
  const pendu = link.addRobot('PENDU');
  const roz = link.addRobot('ROZ');
  link.addRobot('TTROBOT');

  const orange = 0xff9800, purple = 0x9c27b0, blue = 0x2196f3, green = 0x4caf50;
  const todo = (label, preview, status = todoStatus()) => ({ label, action: null, preview, status });

  const crawlerMissions = new MissionMenu(crawler, orange, 'telemetry');
  const penduMissions = new MissionMenu(pendu, purple, 'telemetry');
  const rozMissions = new MissionMenu(roz, blue, 'roz-nav');
  // Roz keeps one URC in control (control.js): say hello, and gate its menu.
  roz.saysHello = true;
  watchControlRequests(roz, blue);
  const rozMissionItem = rozMissions.item();
  rozMissionItem.action = controlGate(roz, blue, rozMissionItem.action);
  // So does Crawler (crawler/python/autonomy/control.py), as on URC-LARGE (main/robots.cpp). A web
  // URC's packets never reach Crawler's STM32, so its controller pauses a run when the HELLOs stop.
  crawler.saysHello = true;
  watchControlRequests(crawler, orange);
  const crawlerMissionItem = crawlerMissions.item();
  crawlerMissionItem.action = controlGate(crawler, orange, crawlerMissionItem.action);
  const nav = Navigator.get();

  const chain = new WindowChain('robots', [
    new RobotWindow('CRAWLER', images.photos.CRAWLER, orange,
      [crawlerMissionItem, todo('SENSORS', radar(crawler), linkStatus(crawler)), todo('MOTORS', gauge())],
      () => crawlerMissions.opened()),
    new RobotWindow('PENDU', images.photos.PENDU, purple,
      [penduMissions.item(), todo('SENSORS', radar(pendu), linkStatus(pendu)), todo('PID', response())],
      () => penduMissions.opened()),
    new RobotWindow('ROZ', images.photos.ROZ, blue, [
      rozMissionItem,
      { label: 'SENSORS', action: controlGate(roz, blue, () => nav.push(makeRozSensors(roz))),
        preview: radar(roz, images.rozTopdown, topdown.anchorX, topdown.anchorY), status: linkStatus(roz) },
      { label: 'SERVOS', action: controlGate(roz, blue, () => nav.push(makeRozServos(roz))), preview: servoRing(roz, 16), status: hottestStatus(roz) },
      { label: 'POWER', action: controlGate(roz, blue, () => nav.push(makeRozPower(roz))), preview: power(), status: linkStatus(roz) },
    ], () => rozMissions.opened()),
    new RobotWindow('TTROBOT', images.photos.TTROBOT, green, []),
  ]);
  return chain;
}
