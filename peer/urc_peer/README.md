# urc_peer: the robots' ESP-NOW bridge

The ESP32 on each robot that passes URC packets between ESP-NOW and the robot's
UART (1 Mbaud, newline-terminated JSON). Copied from `../urc/urc_peer`, which isn't
under version control; this is now the copy to change.

Since 2026-12-16 it splits and joins long packets (`peer/frag.py`, the same
format as the URC's `components/comms/include/comms/fragment.h`), so the robot
can send and receive JSON lines of up to about 3.9 KB.

Roz's bridge (MAC 34:85:18:ab:f6:50, MicroPython 1.22) was updated on 2026-12-16.
Its old files were a newer version than `../urc/urc_peer`: they learned which URC to
answer from the first packet. This version starts with URC-LARGE's MAC, then follows
whichever URC last sent a real packet. Keep-alives (the GEEK's `~`) don't count.

Since 2026-12-17 it tells the robot which URC sent each packet: it adds `"urc"`, the
sender's MAC (`"28:84:85:87:ba:74"`). A robot's packet that starts `{"to":"<mac>",`
goes to that URC only; one with `"to":"web-..."` is for a web URC and isn't sent.
Anything else goes to the URC heard last, as before. This is how Roz keeps one URC in
control (Roz's `python/roz/control.py`). Each URC has its own fragment joiner.
**Not yet installed on Roz's bridge.**

Ctrl-C now stops it at the REPL. The old `main.py` reset on any exception, Ctrl-C
included, which left no way in over USB. That's why the 2026-12-16 update went in
through the ROM bootloader (BOOT held, then RESET), with the filesystem image edited
on the desktop. A full flash backup from before is in `~/roz-bridge-backup/`.

To install, copy all three files to the bridge, then reset it:

    rshell -p /dev/ttyACM0 cp peer/urc_peer/main.py peer/urc_peer/telemetry.py peer/frag.py /pyboard/

A robot whose bridge hasn't been updated still works with the URC for packets
of up to 250 bytes; long ones won't get through.
