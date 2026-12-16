#
#   geek_bridge.py - URC peer bridge for the Waveshare ESP32-S3-GEEK
#   (install as main.py, with display.py alongside for the LCD).
#
#   Stands in for the robot-side urc_peer (../urc/urc_peer): it passes URC
#   packets between ESP-NOW and the desktop's USB serial, so a program on the
#   desktop (tools/robot_sim.py) can play a robot. Packets are JSON text, the
#   same as the MicroPython URC; the bridge doesn't look inside them.
#
#   Serial protocol, one text line each way:
#       desktop -> bridge
#           I               identify -> "I urc-bridge <ver> ch=<n> mac=<hex> urc=<hex|->"
#           U <mac hex>     set the URC's MAC (otherwise learned from its first packet;
#                           until then sends are broadcast)
#           S <json>        send a packet to the URC. Keep lines under ~250 bytes:
#                           MicroPython's USB input buffer drops anything beyond that.
#       bridge -> desktop
#           R <mac hex> <json>   packet received over ESP-NOW
#           # <text>             status, for humans
#

import sys
import time
import select
import binascii
import network
import espnow

VERSION = 1
CHANNEL = 1
BROADCAST = b'\xff' * 6

sta = network.WLAN(network.STA_IF)
sta.active(True)
try:
    sta.disconnect()
except OSError:
    pass
sta.config(channel=CHANNEL)

e = espnow.ESPNow()
e.active(True)
e.add_peer(BROADCAST)

urc = None
tx = 0
rx = 0
last_rx = ''
last_tx = ''
my_mac = binascii.hexlify(sta.config('mac')).decode()

# -- display (optional: carry on without it) --------------------------------

try:
    from display import LCD_1inch14
    lcd = LCD_1inch14()
except Exception as err:
    lcd = None
    print('# no display:', repr(err))

_shown = None
_last_draw = 0


def wrap(text, width, rows):
    return [text[i * width:(i + 1) * width] for i in range(rows)]


def draw(force=False):
    global _shown, _last_draw
    if lcd is None:
        return
    now = time.ticks_ms()
    if not force and time.ticks_diff(now, _last_draw) < 300:
        return
    state = (urc, tx, rx, last_rx, last_tx)
    if state == _shown and not force:
        return
    _shown = state
    _last_draw = now
    # display.py defines its own colour values (the panel's order is unusual)
    WHITE, HEAD = lcd.white, lcd.green
    lcd.fill(0)
    lcd.text('URC bridge  ch{}'.format(CHANNEL), 4, 4, HEAD)
    lcd.text('me  ' + binascii.hexlify(sta.config('mac'), ':').decode(), 4, 18, WHITE)
    lcd.text('urc ' + (binascii.hexlify(urc, ':').decode() if urc else 'not seen yet'), 4, 30, WHITE)
    lcd.text('tx {}  rx {}'.format(tx, rx), 4, 44, WHITE)
    lcd.text('<- urc', 4, 60, HEAD)
    for row, line in enumerate(wrap(last_rx, 29, 3)):
        lcd.text(line, 4, 72 + row * 10, WHITE)
    lcd.text('-> urc', 4, 104, HEAD)
    lcd.text(last_tx[:29], 4, 116, WHITE)
    lcd.show()


# -- main loop -------------------------------------------------------------

def set_urc(mac):
    global urc
    if mac == urc:
        return
    try:
        e.add_peer(mac)
    except OSError:
        pass  # already a peer
    urc = mac
    print('# urc is', binascii.hexlify(mac).decode())


def handle_line(line):
    global tx, last_tx
    if not line:
        return
    cmd = line[0]
    if cmd == 'I':
        print('I urc-bridge {} ch={} mac={} urc={}'.format(
            VERSION, CHANNEL, my_mac, binascii.hexlify(urc).decode() if urc else '-'))
    elif cmd == 'U':
        set_urc(binascii.unhexlify(line[2:].strip().replace(':', '')))
    elif cmd == 'S':
        packet = line[2:]
        try:
            e.send(urc or BROADCAST, packet, False)
            tx += 1
            last_tx = packet
        except OSError as err:
            print('# send failed', repr(err))
    else:
        print('# unknown command', repr(line[:20]))


def on_packet(mac, msg):
    global rx, last_rx
    if mac != BROADCAST:
        set_urc(mac)
    rx += 1
    try:
        text = msg.decode()
    except UnicodeError:
        print('# non-text packet from', binascii.hexlify(mac).decode())
        return
    last_rx = text
    print('R {} {}'.format(binascii.hexlify(mac).decode(), text))


poll = select.poll()
poll.register(sys.stdin, select.POLLIN)
print('# urc bridge ready, channel', CHANNEL, 'mac', my_mac)
draw(True)

while True:
    if poll.poll(0):
        line = sys.stdin.readline().strip()
        try:
            handle_line(line)
        except Exception as err:     # a garbled line must not stop the bridge
            print('# bad line ({}): {!r}'.format(len(line), err))
    while e.any():
        mac, msg = e.recv(0)
        if mac is None:
            break
        on_packet(mac, msg)
    draw()
    time.sleep_ms(1)
