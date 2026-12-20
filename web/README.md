# The web URC

URC-LARGE's screens in a browser, for a phone or tablet: the same round 480×480
display (scaled to fit), the same windows, chains, swipes, themes and backdrop,
drawn on a canvas. It talks to the robot's computer directly, over WiFi, so the
ESP32 bridge and ESP-NOW stay out of it.

```
phone ── HTTP (WiFi) ──> robot's computer (Roz's Pi)
                          urc_web.py: serves these files, and the link:
                            GET  /urc/events   robot -> URC packets (Server-Sent Events)
                            POST /urc/send     URC -> robot packets
```

The packets are the URC's own JSON (`components/comms/include/comms/link.h`,
`missions.h`), unchanged. Long packets need no fragments here.

## Using it with Roz

Roz (`../Roz/python`) serves it on port 8080 whenever it runs with the URC
(`python3 -m roz`, not `--mission`), from `~/urc-web` on the Pi. To install or update
the files:

    rsync -a --delete web/ pi@192.168.68.79:urc-web/

Then open `http://192.168.68.79:8080/` on the phone. On iOS, Share → Add to Home
Screen gives it the whole screen. Roz's options: `--web-port` (0 turns it off) and
`--web-dir`; or the environment variables `ROZ_WEB_PORT` and `ROZ_WEB_DIR`.

The handheld URC and the web URC can be used at the same time: Roz sends every
packet to both, and takes commands from either.

## The camera pane

On a mission's run screen the web URC shows the phone's camera beside the
round screen (below it in portrait, beside it in landscape), to film the run:
Android won't split-screen its own camera app. It stays while the run's pages
are swiped, and goes when the mission ends (`js/camera.js`, `js/layout.js`).

- **REC / STOP** records by hand.
- **AUTO** (remembered): the recording starts when the mission runs, pauses
  while it's paused (one file a run), and stops when it ends.

720p at 4 Mbps, about 30 MB a minute, MP4 where Chrome can, else WebM. The
recording is kept in the browser's storage as it goes, then sent to the robot's
server once no mission is open (never during a run: the Pi's control loop
shares the CPU), 1 MB a request, carrying on where it stopped after a lost
connection; the phone's copy goes once the server has it all. On the robot it
lands in `video_dir` (Roz: `~/roz-py/logs/videos`) as
`2026-12-20_09-15-24_wander.mp4`, with a `.json` beside it: when (the phone's
clock) each stretch was recorded, and at what time in the video, to match it
to the run's logs across pauses.

The camera needs a secure page. On the robot's plain HTTP, in Chrome on the
phone: `chrome://flags`, **Insecure origins treated as secure**, add
`http://<the robot>:8080`, relaunch. Without it the pane says so. `localhost`
is secure already, so `tools/robot_sim.py roz --web --video-dir DIR` tests it
on a desktop (`tools/web_console.mjs` gives its Chrome a fake camera).

## Testing without a robot

    python3 tools/robot_sim.py roz --web           # or pendu, crawler; --web-port 8090

serves the web URC from this folder and plays the robot (missions, telemetry,
SENSORS, SERVOS, calibration), as it does through the GEEK for the URC. Open
`http://localhost:8080/`, or this machine's address on a phone.

`tools/web_console.mjs` drives it in a headless Chrome, like `tools/urc_console.py`
drives the URC: touch steps, screenshots and injected packets.

    node tools/web_console.mjs open http://localhost:8090/
    node tools/web_console.mjs do "tap:240,200" "wait:500" "swipe:right" "snap:a.png"
    node tools/web_console.mjs do 'rx:{"rv":11.6}'
    node tools/web_console.mjs quit

Steps: `tap:X,Y`, `down/move/up:X,Y`, `wait:MS`, `swipe:right|left|up` (next,
previous, back), `hold:MS` (swipe up and hold), `rx:JSON`, `snap:FILE`.
The same steps work in the page's URL: `?script=tap:240,200;wait:500`. Other URL
options: `?server=http://host:8080` (a robot server other than the page's) and
`?theme=modern_light`.

## How it maps to the URC's code

| URC (C++)                         | Web (`js/`)                 |
|-----------------------------------|-----------------------------|
| `ui/nav/` Navigator, WindowChain  | `nav.js`                    |
| `ui/theme.*`, `data/theme-*.json` | `theme.js`, `themes/` (listed in `themes/index.json`) |
| `ui/draw.h` Painter               | `draw.js`                   |
| `ui/backdrop.*`                   | `backdrop.js` (no dithering needed) |
| `components/comms`                | `link.js`                   |
| `robots.cpp`, `robot_windows.cpp` | `screens/robots.js`         |
| `card_window.*`, `card_previews.*`| `screens/cards.js`          |
| `mission_menu.*`, `mission_windows.*`, `run_screens.*` | `screens/missions.js` |
| `admin/theme/diagnostics_window.*`| `screens/admin.js`          |
| `info_overlay.*`                  | `screens/info.js`           |
| `roz_draw.h`, `roz_page.h`        | `screens/roz_draw.js`, `screens/roz_page.js` |
| `roz_run.*`                       | `screens/roz_run.js`        |
| `roz_sensors.*`, `roz_servos.cpp` | `screens/roz_sensors.js`, `screens/roz_servos.js` |
| `roz_power.cpp` | `screens/roz_power.js` |
| `calibrate_run.*`                 | `screens/calibrate_run.js`  |

A change to a screen on the URC wants the same change here.

Differences from the URC:

- Only the robot whose computer served the page is linked. The others' cards say
  "not on this link".
- No screensaver (the phone has its own). Run screens ask the browser to keep the
  screen on, but browsers allow that only over HTTPS, so it usually won't.
- The URC's battery is the phone's, where the browser tells (Chrome on Android
  does, Safari doesn't). DIAGNOSTICS shows the touch, the screen and the link
  instead of the URC's hardware checks.
- A press that moves more than 24 px is no longer a tap. On the URC only leaving
  the button cancels it.
- The page around the circle counts too. A faint ring marks the screen's edge, and a swipe up
  can start anywhere below the circle. Presses off the circle never reach a window.

The files are plain ES modules with no build step. `img/roz_*.png` and
`js/roz_geom.js` come from `tools/make_roz_topdown.py --web`. The photos are copies of
`assets/robots/`. The font is Montserrat Medium (LVGL's), under the SIL Open
Font License (`fonts/OFL.txt`).
