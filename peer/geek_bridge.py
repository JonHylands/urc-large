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
#                           Longer packets are sent as fragments (peer/frag.py), one
#                           per S line; the bridge passes them through, and passes
#                           the URC's fragments back the same way (R lines).
#       bridge -> desktop
#           K                    an S line was handled (sent, or failed): ready for the next
#           R <mac hex> <json>   packet received over ESP-NOW
#           # <text>             status, for humans
#

import sys
import time
import select
import binascii
import network
import espnow

VERSION = 4
CHANNEL = 1
BROADCAST = b'\xff' * 6
# While the bridge sends nothing (a robot that only talks while running, like
# Roz paused), the GEEK stops acknowledging the URC's packets and they're
# lost. A 1-byte broadcast every 200 ms when idle keeps it listening; the URC
# ignores packets that aren't JSON.
KEEPALIVE_MS = 200
KEEPALIVE = b'~'

sta = network.WLAN(network.STA_IF)
sta.active(True)
try:
    sta.disconnect()
except OSError:
    pass
sta.config(channel=CHANNEL)
# Power saving lets the radio doze and miss packets (they go unacknowledged),
# which MicroPython's ESP-NOW docs warn about: keep it awake.
try:
    sta.config(pm=sta.PM_NONE)
except (AttributeError, ValueError):
    pass

e = espnow.ESPNow()
# The default receive buffer (526 bytes) holds only two packets: a burst of
# fragments from the URC overflows it while the LCD is being drawn.
e.config(rxbuf=8192)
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
    global tx, last_tx, last_send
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
            last_send = time.ticks_ms()
            tx += 1
            last_tx = packet
        except OSError as err:
            print('# send failed', repr(err))
        print('K')  # flow control: the desktop sends its next line after this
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


last_send = time.ticks_ms()


def keepalive():
    global last_send
    now = time.ticks_ms()
    if time.ticks_diff(now, last_send) >= KEEPALIVE_MS:
        try:
            e.send(BROADCAST, KEEPALIVE, False)
        except OSError:
            pass
        last_send = now


poll = select.poll()
poll.register(sys.stdin, select.POLLIN)
print('# urc bridge ready, channel', CHANNEL, 'mac', my_mac)
draw(True)

while True:
    if poll.poll(0):
        line = sys.stdin.readline().rstrip('\r\n')  # not strip(): a fragment may end in a space
        try:
            handle_line(line)
        except Exception as err:     # a garbled line must not stop the bridge
            print('# bad line ({}): {!r}'.format(len(line), err))
    while e.any():
        mac, msg = e.recv(0)
        if mac is None:
            break
        on_packet(mac, msg)
    keepalive()
    draw()
    time.sleep_ms(1)
