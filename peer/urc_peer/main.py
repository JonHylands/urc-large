
from telemetry import Telemetry
from machine import UART, Pin
import machine
import time
import json


# The URC to send to until one is heard: URC-LARGE. The bridge then answers
# whichever URC spoke to it last (the old MicroPython URC was f4:12:fa:9f:1c:30).
URC_MAC_ADDRESS = b'\x28\x84\x85\x87\xba\x74'


class Metro:
  def __init__(self, interval_millis):
    self.interval = interval_millis
    self.previous = time.ticks_ms()

  def setInterval(self, interval_millis):
    self.interval = interval_millis

  def check(self):
    now = time.ticks_ms()
    if self.interval == 0:
      self.previous = now
      return True
    if (now - self.previous) >= self.interval:
      self.previous = now
      return True
    return False

  def reset(self):
    self.previous = time.ticks_ms()


class RobotComms:
    def __init__(self):
        self.comms = Telemetry(URC_MAC_ADDRESS)
        self.comms.register_telemetry_callback(self.command_callback)
        # rxbuf: a whole long packet (up to ~3.9 KB, sent on as fragments) fits.
        self.robot_port = UART(1, baudrate=1000000, tx=43, rx=44, rxbuf=4096, timeout=1000)

    def command_callback(self, packet):
        print('Got command from URC: {}'.format(packet))
        packet_bytes = json.dumps(packet)
        print('Length: {}'.format(len(packet_bytes)))  # the whole packet: fragments are joined already
        self.robot_port.write(packet_bytes)
        self.robot_port.write('\n')

    def update(self):
        if self.robot_port.any():
            time.sleep_ms(10)
            line = self.robot_port.readline()
            print('Got command from robot: {}'.format(line[:120]))
            try:
                self.comms.send_packet(line)  # split into fragments if long
            except ValueError as err:     # longer than frag.MAX_MESSAGE
                print('Not sent: {}'.format(err))


print('URC Telemetry on Robot (ESP32), long packets supported')

led = Pin(21, Pin.OUT)
led.off()

led_value = 0
led_metro = Metro(250)

rc = RobotComms()
try:
    while True:
        if led_metro.check():
            led.value(led_value)
            led_value = led_value ^ 1
        rc.update()
        time.sleep_ms(1)
except KeyboardInterrupt:
    # Ctrl-C (rshell, mpremote) stops here, at the REPL, so files can be copied.
    # (A bare except used to catch it too and reset, which left no way in over USB.)
    print('Stopped')
except Exception as err:
    print('Bridge failed: {!r}; resetting'.format(err))
    machine.reset()
