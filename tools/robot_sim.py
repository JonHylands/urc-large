#!/usr/bin/env python3
"""Pretend to be a robot, talking to URC-LARGE through the GEEK bridge.

The GEEK (peer/geek_bridge.py) passes ESP-NOW packets to and from this
script over USB serial. This plays the robot side of the MicroPython URC's
protocol: it streams telemetry and answers the URC's commands.

    python3 tools/robot_sim.py pendu            # or roz, crawler
    python3 tools/robot_sim.py pendu --port /dev/ttyACM0 --rate 5
    python3 tools/robot_sim.py roz --web           # no GEEK: serve the web URC instead
                                                   # (http://this-machine:8080/ on a phone)

roz is modelled on the real Roz (python/roz in the Roz repo): positions in
mm, heading in degrees with 0 along +x and increasing toward +y, telemetry at
10 Hz and only while running. It walks a pretend room with a few posts, so
its five range sensors (and the URC's radar) have something to see. Besides
Roz's real keys it sends the ones URC-LARGE proposes: rng, att, ht, ps, lt.
Between missions it serves the SENSORS screen (SENSORS-START/STOP, TORQUE),
lying down while someone moves its legs, head and tail by hand, one part
at a time (servos with torque on hold still).

Needs pyserial (not with --web). Ctrl-C to stop.
"""
import argparse
import json
import math
import random
import sys
import time


# Long packets are split into fragments and joined again (peer/frag.py, the
# same format as the URC and the robots' bridge). The GEEK bridge passes
# fragments through untouched: its USB input only takes lines of about 250
# bytes, so the splitting happens here.
import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "peer"))
import frag  # noqa: E402

# Old URC telemetry keys (see ../urc/code/*_window.py process_telemetry_packet):
#   rv volts, heading deg, pos [x,y] m, t_pos [x,y] m, t_name, nav, obstacle,
#   gps_sc sats, gps_sf fix (0 none, 1 GPS, 2 DGPS), state (Crawler's FSM)
ROBOTS = {
    "pendu":   {"volts": 7.9,  "nav": "IMU",  "obstacles": True, "gps": False},
    "roz":     {"volts": 11.8, "nav": "ODOM", "obstacles": True, "gps": False},
    "crawler": {"volts": 12.3, "nav": "GPS",  "obstacles": False, "gps": True},
}
TARGETS = [("S", 0.0, 0.0), ("1", 8.0, 3.0), ("2", 12.0, -4.0), ("3", 4.0, -9.0), ("F", 0.0, 0.0)]
SPEED = 0.6  # m/s when running

# What each robot says it can do (the URC asks: MISSION-CATEGORIES, then
# MISSION-LIST per category). Roz's normal missions match its navigators.py.
def _m(name, desc, screen=None, steps=None):
    m = {"name": name, "desc": desc}
    if screen:
        m["screen"] = screen
    if steps:
        m["steps"] = steps
    return m


CATALOG = {
    "roz": [  # Normal and Tests as in ../Roz/python/roz/navigators.py; Calibration is made up
        {"name": "Normal", "accent": "2196F3",
         "desc": "Roz's walking missions. Each starts paused: tap the run screen to go.",
         "missions": [
             _m("Wander", "Wanders forwards, veering away from obstacles at the sides and turning in place at "
                          "ones in front, for as long as you let it."),
             _m("Quick Trip", "Walks 4.63 m along its starting heading, turns around, and walks back to the start."),
         ]},
        {"name": "Tests", "accent": "26A69A",
         "desc": "Bench tests, for checking the gait, the IMU and the sensors.",
         "missions": [
             _m("Simple", "Turns in place: handy for checking the gait and the IMU."),
             _m("Straight", "Walks straight ahead, ramping up to full speed."),
             _m("Sidestep", "Steps sideways at the escape speed, to check which way positive side speed "
                            "moves the body."),
             _m("Lidar Scan", "Stands, then shifts the body forward and turns the head to one side, ready to "
                              "scan. Unfinished: it stops once the body has shifted."),
         ]},
        {"name": "Calibration", "accent": "FFC107",
         "desc": "Setting up Roz's sensors. Results are saved on the robot.",
         "missions": [
             _m("IMU", "Calibrates the head's BNO085: its gyro, accelerometer and magnetometer. "
                       "Takes about a minute; the URC shows how it's going.", "calibrate",
                ["Lay Roz on a flat, still surface.",
                 "Press START and wait for the gyro to settle.",
                 "Pick Roz up and turn it slowly through each axis.",
                 "When the quality reads HIGH, press SAVE."]),
             _m("Range sensors", "Not written yet: shows the generic screen, to try an unknown screen id.",
                "range-cal"),
         ]},
    ],
    "pendu": [
        {"name": "Normal", "accent": "9C27B0", "desc": "Pendu's missions.",
         "missions": [_m("Balance", "Stands up and balances in place."),
                      _m("Quick Trip", "Drives out and back."),
                      _m("Line Follow", "Follows a line on the floor."),
                      _m("Wander", "Drives around, avoiding obstacles.")]},
    ],
    "crawler": [
        {"name": "Normal", "accent": "FF9800", "desc": "The Crawler's missions.",
         "missions": [_m("Magellan", "Drives a course of GPS cones, as at a RoboMagellan contest."),
                      _m("Waypoint", "Drives to each waypoint in turn."),
                      _m("Wander", "Drives around, avoiding obstacles.")]},
    ],
}
CALIBRATE_S = 12.0  # how long the fake calibration takes


class Robot:
    sends_when_paused = True

    def __init__(self, name):
        self.name = name
        self.cfg = ROBOTS[name]
        self.running = False
        self.paused = False
        self.mission = None
        self.x = self.y = 0.0
        self.heading = 90.0
        self.target = 1
        self.volts = self.cfg["volts"]
        self.pid = {"p": 1.25, "i": 0.05, "d": 0.4}
        self.state = "IDLE"

    # -- missions, as the robot describes them; and the fake calibration --
    calib_start = None    # time.monotonic() when a calibration started
    calib_saved = False
    next_calib = 0.0

    def handle_missions(self, packet, send):
        """MISSION-CATEGORIES / MISSION-LIST / CALIBRATE-SAVE, and starting a
        calibration. Returns True if the packet was handled here."""
        kind = packet.get("type")
        cats = CATALOG.get(self.name, [])
        if kind == "MISSION-CATEGORIES":
            send({"type": "categories", "list": [
                {"name": c["name"], "accent": c["accent"], "count": len(c["missions"]), "desc": c["desc"]}
                for c in cats]})
            return True
        if kind == "MISSION-LIST":
            for c in cats:
                if c["name"] == packet.get("cat"):
                    send({"type": "missions", "cat": c["name"], "list": c["missions"]})
            return True
        if kind == "MISSION-STARTED" and packet.get("cat") == "Calibration":
            self.mission = packet.get("mission_name")
            self.calib_start, self.calib_saved = time.monotonic(), False
            print(f"   calibrating {self.mission!r}")
            return True
        if kind == "MISSION-ENDED" and self.calib_start is not None:
            self.calib_start = None
            print("   calibration ended")
            return True
        if kind == "CALIBRATE-SAVE":
            if self.calib_start is not None and self.calib_progress() >= 90:
                self.calib_saved = True
                print("   calibration saved")
            send(self.calib_packet())
            return True
        return False

    def calib_progress(self):
        if self.calib_start is None:   # CALIBRATE-SAVE with no calibration running
            return 0
        return min(100, int(100 * (time.monotonic() - self.calib_start) / CALIBRATE_S))

    def calib_packet(self):
        p = self.calib_progress()
        q = 0 if p < 25 else 1 if p < 50 else 2 if p < 85 else 3
        steps = ["Hold still: the gyro is settling", "Turn slowly about the X axis",
                 "Turn slowly about the Y axis", "Turn slowly about the Z axis", "Done: press SAVE"]
        msg = "Saved on the robot" if self.calib_saved else steps[min(4, p * 5 // 100)]
        return {"type": "calib", "p": p, "q": q, "msg": msg, "ready": q >= 3, "saved": self.calib_saved}

    def mission_packets(self, now):
        if self.calib_start is None or now < self.next_calib:
            return []
        self.next_calib = now + 0.3
        return [self.calib_packet()]

    # -- commands from the URC --
    def handle(self, packet, send):
        if self.handle_missions(packet, send):
            return
        kind = packet.get("type")
        if kind == "MISSION-STARTED":
            # The URC opens its run screen paused; it sends MISSION-STATUS to go.
            self.running, self.paused = True, True
            self.mission = packet.get("mission_name", "?")
            self.x = self.y = 0.0
            self.target = 1
            self.state = "PAUSED"
        elif kind == "MISSION-STATUS":
            self.paused = bool(packet.get("paused"))
            self.state = "PAUSED" if self.paused else "NAVIGATE"
        elif kind == "MISSION-ENDED":
            self.running = False
            self.state = "IDLE"
        elif kind == "GET_PID":
            send({"pid_p": self.pid["p"], "pid_i": self.pid["i"], "pid_d": self.pid["d"]})
        elif kind == "SET_PID":
            for k in ("p", "i", "d"):
                if f"{k}_value" in packet:
                    self.pid[k] = packet[f"{k}_value"]
            print(f"   PID now P={self.pid['p']} I={self.pid['i']} D={self.pid['d']}")
        else:
            print(f"   (unknown command type {kind!r})")

    # -- simulation step --
    def step(self, dt):
        self.volts = max(self.cfg["volts"] - 1.5, self.volts - dt * 0.0005)
        if not self.running or self.paused:
            return
        name, tx, ty = TARGETS[self.target]
        dx, dy = tx - self.x, ty - self.y
        dist = math.hypot(dx, dy)
        if dist < 0.3:
            if self.target < len(TARGETS) - 1:
                self.target += 1
            else:
                self.running = False
                self.state = "DONE"
            return
        want = math.degrees(math.atan2(dx, dy)) % 360  # 0 = north (+y), clockwise
        turn = ((want - self.heading + 540) % 360) - 180
        self.heading = (self.heading + max(-90 * dt, min(90 * dt, turn))) % 360
        h = math.radians(self.heading)
        self.x += math.sin(h) * SPEED * dt
        self.y += math.cos(h) * SPEED * dt

    def telemetry(self):
        name, tx, ty = TARGETS[self.target]
        t = {
            "rv": round(self.volts, 2),
            "heading": round(self.heading, 1),
            "pos": [round(self.x, 2), round(self.y, 2)],
            "t_pos": [tx, ty],
            "t_name": name,
            "nav": self.cfg["nav"],
        }
        if self.cfg["obstacles"]:
            t["obstacle"] = random.choice([0, 0, 0, 1])
        if self.cfg["gps"]:
            t["gps_sc"] = random.randint(9, 12)
            t["gps_sf"] = 2
            t["state"] = self.state
        return t


# --------------------------------------------------------------------------
# Roz
# --------------------------------------------------------------------------

# Pretend room, mm: walls of a 7 x 2.6 m box around the start, and some posts.
ROOM = (-1500, -1300, 5500, 1300)            # x0, y0, x1, y1
POSTS = [(1800, -600, 150), (2600, 700, 200), (3800, -200, 120), (900, 800, 180)]  # x, y, r
SENSORS = [0, -45, 45, -90, 90]              # F, FL, FR, L, R: degrees, + = right
RANGE_MAX = 1300                             # mm, the sensors' short mode
OBSTACLE = 250                               # mm, Roz's FRONT/SIDE_SENSOR_OBSTACLE
HEAD_AHEAD = 330                             # mm from Roz's centre to its sensors
ROZ_SPEED = 110                              # mm/s walking
ROZ_TURN = 35                                # deg/s


def ray(x, y, ang_deg):
    """Distance (mm) from (x, y) along ang_deg (Roz frame) to the first wall or post."""
    dx, dy = math.cos(math.radians(ang_deg)), math.sin(math.radians(ang_deg))
    best = RANGE_MAX
    x0, y0, x1, y1 = ROOM
    for t in ((x0 - x) / dx if dx < 0 else (x1 - x) / dx if dx > 0 else None,
              (y0 - y) / dy if dy < 0 else (y1 - y) / dy if dy > 0 else None):
        if t is not None and 0 < t < best:
            best = t
    for px, py, r in POSTS:
        fx, fy = x - px, y - py
        b = fx * dx + fy * dy
        c = fx * fx + fy * fy - r * r
        disc = b * b - c
        if disc >= 0:
            t = -b - math.sqrt(disc)
            if 0 < t < best:
                best = t
    return best


class Control:
    """Which URC controls the robot: the rules of Roz's python/roz/control.py, in short.
    The first URC heard has control; another asks (CONTROL-REQUEST) and the controller answers
    (CONTROL-ANSWER); a controller silent for SILENT_S loses it to the next URC heard. Packets
    carry "urc" (the sender: a MAC, or web-<id>); ours carry "to"."""
    SILENT_S = 10.0

    def __init__(self, on_handover):
        self.on_handover = on_handover
        self.controller = self.asking = None
        self.names, self.heard = {}, {}

    def name(self, urc):
        return self.names.get(urc) or urc or ""

    def tell(self, send, urc, **extra):
        send({"to": urc, "type": "control", "you": urc == self.controller, "by": self.name(self.controller), **extra})

    def hand_to(self, send, urc):
        old, self.controller, self.asking = self.controller, urc, None
        print(f"   control: {self.name(old) or 'nobody'} -> {self.name(urc)}")
        if old is not None:
            self.tell(send, old)
        self.tell(send, urc)
        self.on_handover(old)

    def admit(self, packet, send):
        urc, kind, now = packet.get("urc"), packet.get("type"), time.monotonic()
        if not urc:
            return True
        if packet.get("name"):
            self.names[urc] = str(packet["name"])[:24]
        present = self.controller is not None and now - self.heard.get(self.controller, -1e9) <= self.SILENT_S
        if urc != self.controller and not present:
            self.hand_to(send, urc)
        self.heard[urc] = now
        if urc == self.controller:
            if kind == "CONTROL-ANSWER":
                target = packet.get("for")
                if target is not None and target == self.asking:
                    self.asking = None
                    if packet.get("allow"):
                        self.hand_to(send, target)
                    else:
                        self.tell(send, target, denied=True)
                return False
            if kind in ("HELLO", "CONTROL-REQUEST"):
                self.tell(send, urc)
                return False
            return True
        if kind == "CONTROL-REQUEST":
            self.asking = urc
            send({"to": self.controller, "type": "control-request", "urc": urc, "name": self.name(urc)})
            self.tell(send, urc, asking=True)
        else:
            self.tell(send, urc)
        return False


class Roz(Robot):
    sends_when_paused = False  # Roz's loop only sends telemetry while running

    # Roz.LYING_POSE (robot.py), servo ids 1..16: where it waits between missions.
    LYING = (773, 225, 254, 790, 237, 785, 299, 782, 241, 781, 249, 772, 744, 298, 321, 468)
    POSE_IDS = (1, 2, 7, 8, 13, 14, 15)   # coxas, head yaw, tail base, tail end

    def __init__(self, name):
        super().__init__(name)
        self.reset()
        self.temp = 38.0
        self.phase = 0.0
        self.sensors = False              # the URC's SENSORS or SERVOS screen is open
        self.servos_ms = 500              # servo packets this often (the SERVOS screen asks for 200)
        self.torque = [False] * 16        # lying down: relaxed
        self.pos = [float(v) for v in self.LYING]   # present positions, ids 1..16
        self.next_sensors = self.next_servos = 0.0
        self.t0 = time.monotonic()
        self.control = Control(self.handed_over)

    def handed_over(self, old):
        """A new URC has control: the last one's screens close, and its mission ends."""
        if old is None:
            return
        self.sensors = False
        if self.running:
            self.running = False
            self.nav = "Finished"
            print("   mission ended: control handed over")

    def address(self, obj):
        """Our packets go to the URC in control ("to" first, as Roz does)."""
        if "to" in obj or self.control.controller is None:
            return obj
        return {"to": self.control.controller, **obj}

    def reset(self):
        self.x = self.y = 0.0
        self.heading = 0.0
        self.nav = "Start"
        self.avoid_dir = 0
        self.targets = []
        self.ranges = [RANGE_MAX] * 5

    def handle(self, packet, send):
        if not self.control.admit(packet, send):
            return
        if self.handle_missions(packet, send):
            return
        kind = packet.get("type")
        if kind == "SENSORS-START" and self.running:
            # The SENSORS, SERVOS and POWER screens are for between missions.
            send({"type": "busy", "mission": self.mission})
            print("   sensors screen refused: a mission is running")
        elif kind == "MISSION-STARTED":
            self.mission = packet.get("mission_name", "Wander")
            self.running, self.paused = True, True
            self.reset()
            if self.mission != "Wander":
                # Quick Trip and friends: out to an end zone 3.5 m ahead, then back (the real one: 4.63 m)
                self.targets = [("End Zone", 3500.0, 0.0), ("Start Zone", 0.0, 0.0)]
            print(f"   mission {self.mission!r}: waiting, paused")
        elif kind == "MISSION-ENDED":
            self.running = False
            self.nav = "Finished"
            print("   mission ended")
        elif kind in ("SENSORS-START", "SENSORS-STOP"):
            self.sensors = kind == "SENSORS-START"
            self.servos_ms = int(packet.get("servos_ms") or 500)
            print(f"   sensors screen {'open' if self.sensors else 'closed'}"
                  + (f" (servos every {self.servos_ms} ms)" if self.sensors else ""))
        elif kind == "SHUTDOWN":
            # The POWER screen: Roz ends any mission, lies down, and halts its Pi.
            self.running = False
            self.torque = [False] * 16
            send({"type": "shutdown", "s": 20})
            print("   shutting down (pretend): safe to cut power in 20 s")
        elif kind == "TORQUE":
            on, sid = bool(packet.get("on")), packet.get("id")
            if sid is None:
                self.torque = [on] * 16
            elif 1 <= int(sid) <= 16:
                self.torque[int(sid) - 1] = on
            print(f"   torque {'on' if on else 'off'}: {'all' if sid is None else f'servo {sid}'}")
        else:
            super().handle(packet, send)

    # Standing (the IK at rest), for the hand to unfold a leg toward.
    STANDING = {1: 599, 3: 456, 5: 428, 2: 424, 4: 566, 6: 594, 7: 424, 9: 456, 11: 428, 8: 599, 10: 566, 12: 594}
    # What the hand moves, in turn, 8 s each: the four legs (unfolding toward standing and back),
    # the head (yaw and pitch) and the tail (both servos).
    HAND_PARTS = ((1, 3, 5), (2, 4, 6), (7, 9, 11), (8, 10, 12), (13, 16), (14, 15))
    HAND_SECONDS = 8.0

    def move_by_hand(self, t):
        """Someone moves one part of Roz at a time by hand. Servos holding (torque on) stay put."""
        part = int(t // self.HAND_SECONDS) % len(self.HAND_PARTS)
        b = math.sin(math.pi * (t % self.HAND_SECONDS) / self.HAND_SECONDS) ** 2   # 0 -> 1 -> 0
        for sid in range(1, 17):
            rest = self.LYING[sid - 1]
            target = float(rest)
            if sid in self.HAND_PARTS[part]:
                if sid in self.STANDING:
                    target = rest + (self.STANDING[sid] - rest) * b
                else:
                    swing = {13: -160, 16: 90, 14: 120, 15: 260}[sid]
                    target = rest + swing * math.sin(2 * math.pi * (t % self.HAND_SECONDS) / self.HAND_SECONDS)
            if not self.torque[sid - 1]:
                self.pos[sid - 1] += (target - self.pos[sid - 1]) * 0.3

    def side_packets(self, now):
        """Packets for the SENSORS and SERVOS screens (between missions): sensors at 10 Hz, servos
        every servos_ms. Lying in Roz.LYING_POSE, with someone moving one part at a time by hand
        (only the servos that are relaxed move)."""
        if not self.sensors or self.running:
            return []
        out = []
        t = now - self.t0
        if now >= self.next_sensors:
            self.next_sensors = now + 0.1
            self.move_by_hand(t)
            hx, hy = self.head()
            rng = [min(RANGE_MAX, ray(hx, hy, self.heading + a)) for a in SENSORS]
            pose = [round(self.pos[i - 1]) for i in self.POSE_IDS]
            out.append({"type": "sensors", "rng": [round(r) for r in rng],
                        "raw": [round(min(RANGE_MAX, r + random.uniform(-15, 15))) for r in rng],
                        "imu": [-3 + random.randint(-1, 1), 1 + random.randint(-1, 1), round(self.heading) % 360],
                        "flow": [random.randint(-2, 2) + round(4 * math.cos(t * 0.3)), random.randint(-2, 2)],
                        "rv": round(self.volts, 1), "ps": "battery",
                        "btn": 1 if int(t) % 15 == 0 else 0, "pose": pose})
        # Never both at once: the GEEK's USB input buffer can't take two packets in one burst.
        elif now >= self.next_servos:
            self.next_servos = now + self.servos_ms / 1000
            temps = [36 + (i * 7) % 9 for i in range(16)]
            temps[10] = 52  # LR tibia runs warm
            out.append({"type": "servos", "t": temps, "v": [round(self.volts * 10) - (i % 2) for i in range(16)],
                        "q": [1 if on else 0 for on in self.torque],
                        "p": [round(v) for v in self.pos],
                        "l": [(8 + i % 5) if on else 0 for i, on in enumerate(self.torque)]})
        return out

    def head(self):
        h = math.radians(self.heading)
        return self.x + HEAD_AHEAD * math.cos(h), self.y + HEAD_AHEAD * math.sin(h)

    def step(self, dt):
        self.volts = max(10.6, self.volts - dt * 0.0004)
        hx, hy = self.head()
        self.ranges = [min(RANGE_MAX, ray(hx, hy, self.heading + a) + random.uniform(-8, 8)) for a in SENSORS]
        if not self.running or self.paused:
            return
        self.phase += dt / 0.8 * 2 * math.pi  # 0.8 s gait cycle
        self.temp = min(56.0, self.temp + dt * 0.02)
        f, fl, fr, l, r = self.ranges
        if min(f, fl, fr) < OBSTACLE or (self.nav == "Obstacle" and min(f, fl, fr) < OBSTACLE + 50):
            if self.nav != "Obstacle":
                self.avoid_dir = 1 if (fr + r) > (fl + l) else -1
            self.nav = "Obstacle"
            self.heading = (self.heading + self.avoid_dir * ROZ_TURN * 1.5 * dt) % 360
            return
        if self.targets:
            name, tx, ty = self.targets[0]
            if math.hypot(tx - self.x, ty - self.y) < 200:
                self.targets.pop(0)
                if not self.targets:
                    self.nav = "Finished"
                    self.running = False
                    return
                self.nav = "TurnAround"
            want = math.degrees(math.atan2(ty - self.y, tx - self.x)) % 360
            turn = ((want - self.heading + 540) % 360) - 180
            self.heading = (self.heading + max(-ROZ_TURN * dt, min(ROZ_TURN * dt, turn))) % 360
            if abs(turn) < 30:
                self.nav = "Walking"
        else:
            self.nav = "Walking"
            self.heading = (self.heading + random.uniform(-20, 20) * dt) % 360
        h = math.radians(self.heading)
        self.x += math.cos(h) * ROZ_SPEED * dt
        self.y += math.sin(h) * ROZ_SPEED * dt

    def telemetry(self):
        name, tx, ty = self.targets[0] if self.targets else ("", 0.0, 0.0)
        walking = self.running and not self.paused
        return {
            "heading": round(self.heading),
            "pos": [round(self.x, 1), round(self.y, 1)],
            "t_pos": [round(tx, 1), round(ty, 1)],
            "t_name": name,
            "nav": self.nav,
            "obstacle": "-----",
            "rv": round(self.volts, 1),
            "rng": [round(v) for v in self.ranges],
            "att": [round(3 * math.sin(self.phase) if walking else 0, 1),
                    round(4 * math.sin(self.phase + 1.3) if walking else 0, 1)],
            "ht": [round(self.temp), 7],
            "ps": "battery",
            "lt": round(20 + random.uniform(0, 1.5), 1),
        }


sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "protocol"))
import urc_protocol  # noqa: E402  (protocol/: the one definition of the packets)


def off_protocol(packet, direction):
    """Say so if a packet doesn't match protocol/urc_protocol.schema.json."""
    errors = urc_protocol.check(packet, direction)
    if errors:
        print("!! off the protocol: " + "; ".join(errors))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("robot", choices=sorted(ROBOTS))
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--rate", type=float, help="telemetry packets per second (default: roz 10, others 5)")
    ap.add_argument("--quiet", action="store_true", help="don't print each telemetry packet")
    ap.add_argument("--web", action="store_true",
                    help="no GEEK: serve the web URC (web/) and talk to it over HTTP (web/urc_web.py)")
    ap.add_argument("--web-port", type=int, default=8080, help="with --web: the port (default %(default)s)")
    ap.add_argument("--video-dir", help="with --web: keep the camera pane's recordings here (default: none)")
    args = ap.parse_args()
    if args.web:
        return main_web(args)

    import serial
    port = serial.Serial(args.port, 115200, timeout=0.01)
    port.reset_input_buffer()
    port.write(b"I\n")
    robot = Roz(args.robot) if args.robot == "roz" else Robot(args.robot)
    rate = args.rate or (10.0 if args.robot == "roz" else 5.0)

    splitter = frag.Splitter(236)  # + "S " and the newline: under the GEEK's ~250-byte line limit
    joiners = {}
    rx = {"buf": b"", "lines": [], "owed": False}  # serial input, split into lines; send() may read ahead

    def read_lines():
        rx["buf"] += port.read(4096)
        while b"\n" in rx["buf"]:
            raw, rx["buf"] = rx["buf"].split(b"\n", 1)
            rx["lines"].append(raw)

    def wait_ready(timeout=0.3):
        """Wait for the bridge's K (it has taken the last S line). Other lines are kept."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            for i, raw in enumerate(rx["lines"]):
                if raw.rstrip(b"\r") == b"K":
                    del rx["lines"][i]
                    return True
            read_lines()
        return False

    def send(obj):
        obj = getattr(robot, "address", lambda o: o)(obj)
        off_protocol(obj, "to_urc")
        line = json.dumps(obj, separators=(",", ":"))
        try:
            parts = splitter.split(line)
        except ValueError as err:
            print(f"!! {err}, not sent")
            return
        for part in parts:
            # One line at a time: the GEEK's USB input holds about one line.
            if rx["owed"] and not wait_ready():
                print("!! bridge didn't answer K in time (an old bridge?)")
            port.write(b"S " + part + b"\n")
            rx["owed"] = True
        if not args.quiet or "pid_p" in obj or len(parts) > 1:
            print(f"-> {line[:200]}{'...' if len(line) > 200 else ''}"
                  + (f"  ({len(line)} bytes in {len(parts)} fragments)" if len(parts) > 1 else ""))

    print(f"Simulating {args.robot} on {args.port} at {rate:g} Hz. Ctrl-C to stop.")
    period = 1.0 / rate
    last = next_tx = time.monotonic()
    try:
        while True:
            read_lines()
            while rx["lines"]:
                raw = rx["lines"].pop(0)
                line = raw.decode(errors="replace").rstrip("\r\n")  # not strip(): a fragment may end in a space
                if line.startswith("R "):
                    _, mac, payload = line.split(" ", 2)
                    joiner = joiners.setdefault(mac, frag.Joiner())
                    drops = joiner.drops
                    whole = joiner.feed(payload.encode())
                    if joiner.drops != drops:
                        print(f"!! {mac}: incomplete long packet dropped")
                    if whole is None:
                        continue
                    payload = whole.decode(errors="replace")
                    if len(payload) > frag.PACKET:
                        print(f"   (long packet from {mac}: {len(payload)} bytes)")
                    try:
                        packet = json.loads(payload)
                    except json.JSONDecodeError:
                        print(f"<- {mac}: not JSON: {payload!r}")
                        continue
                    print(f"<- {payload}")
                    if isinstance(packet, dict):
                        packet["urc"] = mac.lower()   # as Roz's bridge does
                    off_protocol(packet, "to_robot")
                    robot.handle(packet, send)
                elif line and line != "K":
                    print(f"   bridge: {line}")
            now = time.monotonic()
            robot.step(now - last)
            last = now
            if now >= next_tx:
                if robot.sends_when_paused or (robot.running and not robot.paused):
                    send(robot.telemetry())
                next_tx = now + period
            for packet in getattr(robot, "side_packets", lambda now: [])(now) + robot.mission_packets(now):
                send(packet)
            time.sleep(0.005)
    except KeyboardInterrupt:
        print()
        return 0


def main_web(args):
    """The same robot, linked to the web URC (web/) over HTTP instead of through the GEEK."""
    import queue
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "web"))
    from urc_web import URCWebServer

    robot = Roz(args.robot) if args.robot == "roz" else Robot(args.robot)
    rate = args.rate or (10.0 if args.robot == "roz" else 5.0)
    inbox = queue.Queue()
    web_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "web")
    server = URCWebServer(args.robot.upper(), inbox.put, web_dir=web_dir, port=args.web_port,
                          server_name="robot_sim", video_dir=args.video_dir).start()

    def send(obj):
        obj = getattr(robot, "address", lambda o: o)(obj)
        off_protocol(obj, "to_urc")
        server.send(obj)
        if not args.quiet or "pid_p" in obj:
            line = json.dumps(obj, separators=(",", ":"))
            print(f"-> {line[:200]}{'...' if len(line) > 200 else ''}")

    print(f"Simulating {args.robot} for the web URC at {rate:g} Hz. Ctrl-C to stop.")
    period = 1.0 / rate
    last = next_tx = time.monotonic()
    try:
        while True:
            while True:
                try:
                    packet = inbox.get_nowait()
                except queue.Empty:
                    break
                print(f"<- {json.dumps(packet, separators=(',', ':'))}")
                off_protocol(packet, "to_robot")
                robot.handle(packet, send)
            now = time.monotonic()
            robot.step(now - last)
            last = now
            if now >= next_tx:
                if robot.sends_when_paused or (robot.running and not robot.paused):
                    send(robot.telemetry())
                next_tx = now + period
            for packet in getattr(robot, "side_packets", lambda now: [])(now) + robot.mission_packets(now):
                send(packet)
            time.sleep(0.005)
    except KeyboardInterrupt:
        print()
        server.close()
        return 0


if __name__ == "__main__":
    sys.exit(main())
