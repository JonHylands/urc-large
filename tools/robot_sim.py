#!/usr/bin/env python3
"""Pretend to be a robot, talking to URC-LARGE through the GEEK bridge.

The GEEK (peer/geek_bridge.py) passes ESP-NOW packets to and from this
script over USB serial. This plays the robot side of the MicroPython URC's
protocol: it streams telemetry and answers the URC's commands.

    python3 tools/robot_sim.py pendu            # or roz, crawler
    python3 tools/robot_sim.py pendu --port /dev/ttyACM0 --rate 5

Needs pyserial. Ctrl-C to stop.
"""
import argparse
import json
import math
import random
import sys
import time

import serial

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


class Robot:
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

    # -- commands from the URC --
    def handle(self, packet, send):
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


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("robot", choices=sorted(ROBOTS))
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--rate", type=float, default=5.0, help="telemetry packets per second")
    ap.add_argument("--quiet", action="store_true", help="don't print each telemetry packet")
    args = ap.parse_args()

    port = serial.Serial(args.port, 115200, timeout=0.01)
    port.reset_input_buffer()
    port.write(b"I\n")
    robot = Robot(args.robot)

    def send(obj):
        line = json.dumps(obj, separators=(",", ":"))
        if len(line) > 240:
            print(f"!! packet too long ({len(line)} bytes), not sent")
            return
        port.write(f"S {line}\n".encode())
        if not args.quiet or "pid_p" in obj:
            print(f"-> {line}")

    print(f"Simulating {args.robot} on {args.port} at {args.rate:g} Hz. Ctrl-C to stop.")
    period = 1.0 / args.rate
    last = next_tx = time.monotonic()
    buf = b""
    try:
        while True:
            buf += port.read(512)
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                line = raw.decode(errors="replace").strip()
                if line.startswith("R "):
                    _, mac, payload = line.split(" ", 2)
                    try:
                        packet = json.loads(payload)
                    except json.JSONDecodeError:
                        print(f"<- {mac}: not JSON: {payload!r}")
                        continue
                    print(f"<- {payload}")
                    robot.handle(packet, send)
                elif line:
                    print(f"   bridge: {line}")
            now = time.monotonic()
            robot.step(now - last)
            last = now
            if now >= next_tx:
                send(robot.telemetry())
                next_tx = now + period
            time.sleep(0.005)
    except KeyboardInterrupt:
        print()
        return 0


if __name__ == "__main__":
    sys.exit(main())
