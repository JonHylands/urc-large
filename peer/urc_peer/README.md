# urc_peer: the robots' ESP-NOW bridge

The ESP32 on each robot that passes URC packets between ESP-NOW and the robot's
UART (1 Mbaud, newline-terminated JSON). Copied from `../urc/urc_peer`, which isn't
under version control; this is now the copy to change.

Since 2026-12-16 it splits and joins long packets (`peer/frag.py`, the same
format as the URC's `components/comms/include/comms/fragment.h`), so the robot
can send and receive JSON lines of up to about 3.9 KB.

To install, copy all three files to the bridge, then reset it:

    rshell -p /dev/ttyACM0 cp peer/urc_peer/main.py peer/urc_peer/telemetry.py peer/frag.py /pyboard/

A robot whose bridge hasn't been updated still works with the URC for packets
of up to 250 bytes; long ones won't get through.
