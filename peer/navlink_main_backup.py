#
#   main.py - navlink bridge on the USB dongle (Waveshare ESP32-S3-GEEK)
#
#   Passes packets between the desktop (USB serial) and the robot head
#   (ESP-NOW). See code/navlink.py for the packet format; this file doesn't
#   look inside packets apart from the b'NL' prefix.
#
#   Serial protocol (text lines, so no byte can be mistaken for Ctrl-C):
#       desktop -> dongle
#           I                   identify -> "I navlink-dongle <ver> ch=<n> mac=<hex> peer=<hex|->"
#           C <n>               set the WiFi channel (must match the head's)
#           S <base64>          send a packet to the head (broadcast until
#                               the head has replied once). Keep lines under
#                               ~250 bytes: MicroPython's USB input buffer
#                               (~260 bytes) drops anything beyond that.
#       dongle -> desktop
#           R <mac hex> <base64>    packet received from the head
#           # <text>                status / debug, ignored by the desktop
#
#   The head follows the robot's WiFi access point, which is on channel 1.
#
#   The 1.14" LCD shows the channel, head MAC, packet counts and the last
#   log line streamed from the head.
#

import sys
import time
import select
import binascii
import network
import espnow

VERSION = 1
CHANNEL = 1
MAGIC = b'NL'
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

peer = None
tx = 0
rx = 0
last_line = ''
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


def draw(force=False):
    global _shown, _last_draw
    if lcd is None:
        return
    now = time.ticks_ms()
    if not force and time.ticks_diff(now, _last_draw) < 500:
        return
    state = (peer, tx, rx, last_line, CHANNEL)
    if state == _shown and not force:
        return
    _shown = state
    _last_draw = now
    lcd.fill(0)
    lcd.text('navlink dongle  ch{}'.format(CHANNEL), 4, 6, 0xffff)
    head = binascii.hexlify(peer, ':').decode() if peer else 'not seen yet'
    lcd.text('head ' + head, 4, 24, 0xffff)
    lcd.text('tx {}  rx {}'.format(tx, rx), 4, 42, 0xffff)
    text = last_line
    for row in range(5):
        lcd.text(text[row * 29:(row + 1) * 29], 4, 66 + row * 12, 0xffff)
    lcd.show()


# -- main loop -------------------------------------------------------------

def handle_line(line):
    global tx, CHANNEL
    if not line:
        return
    cmd = line[0]
    if cmd == 'I':
        print('I navlink-dongle {} ch={} mac={} peer={}'.format(
            VERSION, CHANNEL, my_mac,
            binascii.hexlify(peer).decode() if peer else '-'))
    elif cmd == 'C':
        CHANNEL = int(line[2:])
        sta.config(channel=CHANNEL)
        print('# channel', CHANNEL)
    elif cmd == 'S':
        packet = binascii.a2b_base64(line[2:])
        try:
            e.send(peer or BROADCAST, packet, False)
            tx += 1
        except OSError as err:
            print('# send failed', repr(err))


def on_packet(mac, msg):
    global peer, rx, last_line
    if not msg or msg[:2] != MAGIC:
        return
    if peer != mac:
        try:
            e.add_peer(mac)
        except OSError:
            pass
        peer = mac
    rx += 1
    if msg[2:3] == b'L':
        try:
            last_line = msg[5:].decode()
        except UnicodeError:
            pass
    print('R {} {}'.format(binascii.hexlify(mac).decode(),
                           binascii.b2a_base64(msg).decode().strip()))


poll = select.poll()
poll.register(sys.stdin, select.POLLIN)
print('# navlink dongle ready, channel', CHANNEL)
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
