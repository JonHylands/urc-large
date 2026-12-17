#!/usr/bin/env python3
"""Drive URC-LARGE's development console over its USB serial port (main/devconsole.cpp).

    python3 tools/urc_console.py snap shot.png             # save the screen as a PNG
    python3 tools/urc_console.py tap 240 240
    python3 tools/urc_console.py swipe 470 240 300 240 200   # right edge -> next window
    python3 tools/urc_console.py hold 240 470 240 330 200 1300   # swipe up and hold
    python3 tools/urc_console.py log 10                    # print the board's log for 10 s
    python3 tools/urc_console.py rx ROZ '{"rv":11.6}'      # as if ROZ had sent it (long ones are split)
    python3 tools/urc_console.py rxskip 1 ROZ '{...}'      # the same, with fragment 1 lost
    python3 tools/urc_console.py tx ROZ '{"type":"X"}'     # send it to ROZ (long ones are split)
    python3 tools/urc_console.py do "tap 240 240" "sleep 1" "snap a.png"   # several in a row

Opening the port doesn't reset the board. Needs pyserial (and Pillow for snap).
"""
import base64
import re
import sys
import time

import serial

ANSI = re.compile(r'\x1b\[[0-9;]*m')


def open_port(name='/dev/ttyACM0'):
    return serial.Serial(name, 115200, timeout=0.2)


def command(port, line, timeout=5.0):
    port.reset_input_buffer()
    port.write((line + '\n').encode())
    end = time.time() + timeout
    buf = b''
    while time.time() < end:
        buf += port.read(4096)
        if b'OK\n' in buf or b'ERR' in buf:
            break
    for raw in buf.decode(errors='replace').splitlines():
        raw = ANSI.sub('', raw).rstrip()
        if raw and raw != 'OK':
            print(raw)  # errors, and any log lines that came out meanwhile


def snap(port, path, timeout=30.0):
    from PIL import Image
    port.reset_input_buffer()
    port.write(b'snap\n')
    end = time.time() + timeout
    buf = b''
    while time.time() < end and b'SNAPEND' not in buf:
        buf += port.read(65536)
    m = re.search(rb'SNAP (\d+) (\d+) rgb565\n(.*?)\nSNAPEND', buf, re.S)
    if not m:
        sys.exit('no snapshot received')
    w, h = int(m.group(1)), int(m.group(2))
    # Log lines can land in the middle of the data: keep base64 characters only.
    data = base64.b64decode(re.sub(rb'[^A-Za-z0-9+/=]', b'', m.group(3)))
    if len(data) != w * h * 2:
        sys.exit(f'snapshot is {len(data)} bytes, expected {w * h * 2} (garbled by log output?)')
    px = bytearray(w * h * 3)
    for i in range(w * h):
        v = data[2 * i] | (data[2 * i + 1] << 8)
        r, g, b = (v >> 11) & 0x1F, (v >> 5) & 0x3F, v & 0x1F
        px[3 * i:3 * i + 3] = bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
    Image.frombytes('RGB', (w, h), bytes(px)).save(path)
    print(f'saved {path}')


def log(port, seconds):
    end = time.time() + seconds
    buf = b''
    while time.time() < end:
        buf += port.read(4096)
        while b'\n' in buf:
            raw, buf = buf.split(b'\n', 1)
            print(ANSI.sub('', raw.decode(errors='replace')).rstrip(), flush=True)


def run(port, words):
    op = words[0]
    if op == 'snap':
        snap(port, words[1] if len(words) > 1 else 'snap.png')
    elif op == 'log':
        log(port, float(words[1]) if len(words) > 1 else 5)
    elif op == 'sleep':
        time.sleep(float(words[1]))
    elif op in ('rx', 'rxskip', 'tx'):
        command(port, ' '.join(words), timeout=2)
    elif op in ('tap', 'swipe', 'hold'):
        command(port, ' '.join(words), timeout=10)
    else:
        sys.exit(f'unknown command {op!r}\n\n{__doc__}')


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    port = open_port()
    if sys.argv[1] == 'do':
        for step in sys.argv[2:]:
            run(port, step.split())
    else:
        run(port, sys.argv[1:])


if __name__ == '__main__':
    main()
