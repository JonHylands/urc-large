# URC protocol

*Generated from `protocol/urc_protocol.schema.json` by `python3 protocol/urc_protocol.py docs`: change the schema, not this file.*

Every packet between a URC (the handheld, or the web URC) and a robot: one JSON object each. Packets to the robot have an upper-case "type"; packets to the URC a lower-case one, except telemetry, which has none. This file is the one definition: urc-large/protocol is the original, and Roz keeps an identical copy (python/roz/). docs/protocol.md is generated from it (python3 protocol/urc_protocol.py docs). Each message is under $defs, with x-direction (to_robot or to_urc), x-group (a heading for the docs) and an example.

Packets longer than ESP-NOW's 250 bytes (up to about 3.9 KB) go as fragments (`components/comms/include/comms/fragment.h`, `peer/frag.py`).

- `urc`: Who sent it: added on the way to the robot. Roz's bridge adds the sending URC's MAC; the web link adds web- and the page's id.
- `to`: The URC this packet is for (a MAC, or web-<id>). Roz puts it first, so its bridge finds it cheaply; without it, the bridge sends to the URC heard last and the web link to every page.

## Missions

### MISSION-CATEGORIES (URC → robot)

Opening a robot's menu: what mission categories do you have? Answered with categories.

```json
{"type": "MISSION-CATEGORIES"}
```

### MISSION-LIST (URC → robot)

Opening a category: its missions. Answered with missions.

| key | type | required | meaning |
|---|---|---|---|
| `cat` | string | yes | The category's name, from categories. |

```json
{"type": "MISSION-LIST", "cat": "Normal"}
```

### MISSION-STARTED (URC → robot)

A mission's run screen opened. It starts paused: MISSION-STATUS starts it moving.

| key | type | required | meaning |
|---|---|---|---|
| `mission_name` | string | yes |  |
| `cat` | string |  | Its category, if the robot described its missions. |

```json
{"type": "MISSION-STARTED", "mission_name": "Wander", "cat": "Normal"}
```

### MISSION-STATUS (URC → robot)

Pause or resume the running mission (a tap on the run screen).

| key | type | required | meaning |
|---|---|---|---|
| `paused` | boolean | yes |  |

```json
{"type": "MISSION-STATUS", "paused": false}
```

### MISSION-ENDED (URC → robot)

The run screen closed: end the mission (Roz lies down).

```json
{"type": "MISSION-ENDED"}
```

### CALIBRATE-SAVE (URC → robot)

On a calibration mission's screen (screen calibrate): save the calibration.

```json
{"type": "CALIBRATE-SAVE"}
```

### categories (robot → URC)

The answer to MISSION-CATEGORIES, in display order.

| key | type | required | meaning |
|---|---|---|---|
| `list` | object[] | yes |  |

```json
{"type": "categories", "list": [{"name": "Normal", "accent": "2196F3", "count": 2, "desc": "Missions for the floor."}]}
```

### missions (robot → URC)

The answer to MISSION-LIST: a category's missions (an empty list if there's no such category).

| key | type | required | meaning |
|---|---|---|---|
| `cat` | string | yes |  |
| `list` | object[] | yes |  |

```json
{"type": "missions", "cat": "Normal", "list": [{"name": "Wander", "desc": "Walks about, avoiding things."}]}
```

### calib (robot → URC)

A calibration mission's progress. Any subset of the fields.

| key | type | required | meaning |
|---|---|---|---|
| `p` | integer 0..100 |  | Progress, percent. |
| `q` | integer 0..3 |  | Quality, 0..3. |
| `msg` | string |  |  |
| `ready` | boolean |  | Good enough to save. |
| `saved` | boolean |  |  |

```json
{"type": "calib", "p": 40, "q": 2, "msg": "Turn it slowly", "ready": false}
```

### telemetry (no type) (robot → URC)

While a mission runs (Roz: and isn't paused): the robot's state, for the run screens. It has no type. Each key only once it's known; robots send any subset. Roz sends heading, pos, t_pos, t_name, nav, obstacle, rv, rng, att, ht, ps, lt; the old robots heading, pos, nav, obstacle, rv, state, gps_sc, gps_sf, and the PID values in answer to GET_PID.

| key | type | required | meaning |
|---|---|---|---|
| `rv` | number |  | Robot battery or bus voltage, V. |
| `heading` | number |  | Degrees. |
| `pos` | number[2] |  | Position [x, y], the robot's units (Roz: mm). |
| `t_pos` | number[2] |  | The target's position [x, y]. |
| `t_name` | string |  | The target's name; empty: no target. |
| `nav` | string |  | The navigator's state, as text. |
| `obstacle` | integer or string |  | The Crawler sends 0/1; Roz sends a string (today always "-----"). The URC shows either as text. |
| `state` | string |  | The Crawler's state machine. |
| `gps_sc` | integer 0.. |  | GPS satellites. |
| `gps_sf` | `0` / `1` / `2` |  | GPS fix: 0 none, 1 GPS, 2 DGPS. |
| `pid_p` | number |  |  |
| `pid_i` | number |  |  |
| `pid_d` | number |  |  |
| `rng` | number[5] 0.. |  | Averaged ranges F, FL, FR, L, R, mm. |
| `att` | number[2] |  | [pitch, roll], degrees. |
| `ht` | number[2] |  | The hottest servo: [temperature C, servo id]. |
| `ps` | `"battery"` / `"wall"` |  | Power source. |
| `lt` | number 0.. |  | This cycle's loop time, ms. |

```json
{"heading": 12.5, "pos": [412.0, -30.5], "t_pos": [4630.0, 0.0], "t_name": "End Zone", "nav": "Walking", "obstacle": "-----", "rv": 11.8, "rng": [640, 520, 900, 310, 1150], "att": [-2.0, 1.0], "ht": [44, 6], "ps": "battery", "lt": 7.4}
```

## PID (Pendu)

### GET_PID (URC → robot)

Ask for the balance PID values: answered with telemetry pid_p, pid_i, pid_d. (The URC doesn't send it yet.)

```json
{"type": "GET_PID"}
```

### SET_PID (URC → robot)

Set the balance PID values. (The URC doesn't send it yet.)

| key | type | required | meaning |
|---|---|---|---|
| `p_value` | number | yes |  |
| `i_value` | number | yes |  |
| `d_value` | number | yes |  |

```json
{"type": "SET_PID", "p_value": 12.0, "i_value": 0.5, "d_value": 3.0}
```

## SENSORS, SERVOS and POWER screens (Roz, between missions)

### SENSORS-START (URC → robot)

One of these screens is open: stream sensors (10 Hz) and servos. Sent again every 2 s while nothing comes. During a mission Roz answers busy instead.

| key | type | required | meaning |
|---|---|---|---|
| `servos_ms` | integer 1.. |  | Send servos this often (the SERVOS screen: 200). Default 500; Roz's minimum is 100. |

```json
{"type": "SENSORS-START", "servos_ms": 200}
```

### SENSORS-STOP (URC → robot)

The screen closed: stop streaming.

```json
{"type": "SENSORS-STOP"}
```

### TORQUE (URC → robot)

Servo torque on or off: all servos, or one. On holds each servo where it is (its goal is set to its present position first). A mission start turns every servo on again.

| key | type | required | meaning |
|---|---|---|---|
| `on` | boolean | yes |  |
| `id` | integer 1..16 |  | One servo; none: all of them. |

```json
{"type": "TORQUE", "id": 3, "on": false}
```

### SHUTDOWN (URC → robot)

The POWER screen's SHUT DOWN: end any mission (Roz lies down), torque off, halt the Pi. Answered with shutdown.

```json
{"type": "SHUTDOWN"}
```

### sensors (robot → URC)

10 Hz while a screen is open. Each sensor only once it's read.

| key | type | required | meaning |
|---|---|---|---|
| `rng` | number[5] 0.. |  | Averaged ranges F, FL, FR, L, R, mm. |
| `raw` | number[5] 0.. |  | The latest readings, mm. |
| `imu` | number[3] |  | [pitch, roll, yaw], degrees. |
| `flow` | number[2] |  | The flow sensor's [dx, dy], counts. |
| `rv` | number |  | Servo bus voltage, V (the median servo). |
| `ps` | `"battery"` / `"wall"` |  | Power source. |
| `btn` | `0` / `1` |  | The button. |
| `pose` | integer[7] |  | Present positions of LF, RF, LR, RR coxa, Head Yaw, Tail Base, Tail End (servos 1, 2, 7, 8, 13, 14, 15): all that changes Roz's outline from above. |

```json
{"type": "sensors", "rng": [640, 520, 900, 310, 1150], "raw": [652, 515, 893, 318, 1144], "imu": [-2, 1, 37], "flow": [0, 0], "rv": 11.7, "ps": "battery", "btn": 0, "pose": [599, 424, 424, 599, 611, 540, 520]}
```

### servos (robot → URC)

Every servo's health, every 500 ms (or servos_ms) while a screen is open. About 300 bytes, so it goes as fragments. A servo that didn't answer reads as zeros, with position -1.

| key | type | required | meaning |
|---|---|---|---|
| `t` | integer[16] | yes | Temperatures, C. |
| `v` | integer[16] | yes | Voltages x 10. |
| `q` | integer[16] | yes | Torque on: 0/1. |
| `p` | integer[16] |  | Present positions 0..1023; -1: no answer. |
| `l` | integer[16] |  | Load, percent; negative = clockwise. |

```json
{"type": "servos", "t": [36, 43, 41, 39, 37, 44, 42, 40, 38, 36, 52, 41, 39, 37, 44, 42], "v": [116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116], "q": [0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1], "p": [560, 424, 356, 566, 428, 594, 424, 599, 456, 566, 428, 594, 611, 540, 700, 560], "l": [0, 12, 0, 12, 0, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12]}
```

### shutdown (robot → URC)

The answer to SHUTDOWN: the Pi is halting.

| key | type | required | meaning |
|---|---|---|---|
| `s` | number 0.. |  | Safe to cut power after this many seconds. |

```json
{"type": "shutdown", "s": 20}
```

### busy (robot → URC)

The answer to SENSORS-START during a mission: the screen goes back to Roz's menu.

| key | type | required | meaning |
|---|---|---|---|
| `mission` | string |  | The mission running; empty if unnamed. |

```json
{"type": "busy", "mission": "Wander"}
```

## Which URC controls the robot (Roz)

### HELLO (URC → robot)

Every 2 s, to a robot that keeps one URC in control: keeps this URC's control, and asks who has it. Answered with control. A controller not heard for 10 s loses control to the next URC heard.

| key | type | required | meaning |
|---|---|---|---|
| `name` | string |  | This URC's name, shown to the others ("URC ba:74", "web URC k3x9"). |

```json
{"type": "HELLO", "name": "URC ba:74"}
```

### CONTROL-REQUEST (URC → robot)

TAKE CONTROL: ask the controller for control. The controller gets control-request; the asker gets control with asking.

| key | type | required | meaning |
|---|---|---|---|
| `name` | string |  |  |

```json
{"type": "CONTROL-REQUEST", "name": "web URC k3x9"}
```

### CONTROL-ANSWER (URC → robot)

The controller's ALLOW / NO. Only the controller's answer counts. Allowing during a mission ends the mission.

| key | type | required | meaning |
|---|---|---|---|
| `for` | string | yes | The asking URC's id, from control-request. |
| `allow` | boolean | yes |  |

```json
{"type": "CONTROL-ANSWER", "for": "web-k3x9q2ab", "allow": true}
```

### control (robot → URC)

Who has control: the answer to HELLO, sent on any change, and to a URC that isn't in control instead of acting on its packet.

| key | type | required | meaning |
|---|---|---|---|
| `you` | boolean | yes | This URC has control. |
| `by` | string |  | The controller's name. |
| `asking` | boolean |  | Your CONTROL-REQUEST is with the controller. |
| `denied` | boolean |  | The controller said no. |

```json
{"to": "web-k3x9q2ab", "type": "control", "you": false, "by": "URC ba:74", "asking": true}
```

### control-request (robot → URC)

To the controller: another URC asks for control. Answer with CONTROL-ANSWER; the URC asks ALLOW / NO, and no answer in 30 s is no.

| key | type | required | meaning |
|---|---|---|---|
| `name` | string |  |  |

```json
{"to": "28:84:85:87:ba:74", "type": "control-request", "urc": "web-k3x9q2ab", "name": "web URC k3x9"}
```
