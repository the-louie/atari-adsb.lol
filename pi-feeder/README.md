# Pi feeder: live traffic from a Raspberry Pi

`flightradar` lets a Raspberry Pi take the ESP32's place. It fetches live
aircraft from adsb.lol and sends them to ADSB.PRG over the Pi's serial port,
in the same protocol the ESP32 uses. The work is done by the ESP32 simulator
(`utils/sim/esp32sim.py`); this script only picks the port, the live source
and the maps.

Tested on a Raspberry Pi 5 with a Mega STE on Modem 1 (TOS 2.06).

## What you need

- A Raspberry Pi with its UART on GPIO 14/15 (header pins 8 and 10).
- An RS-232 level converter for 3.3 V logic, with a MAX3232 or SP3232 chip.
  The Pi's pins are 3.3 V logic and RS-232 runs at about ±6 V or more, so the
  Pi must never be wired straight to the Atari.
- A 9-pin null-modem connection to the Atari (see below).

One cheap MAX3232 board (sold as "HW-044", 4-pin header) worked in a loopback
test but echoed the Atari's own sending back into the Atari, so commands
were garbled. A board with an SP3232EEN chip and screw terminals worked.
If the Atari shows what it just sent coming back, try another board.

## Wiring

Pi header to converter (power the converter from **3.3 V**, even if its
terminal is marked 5V, so its logic outputs stay safe for the Pi):

| Pi header pin | Signal | Converter |
|---|---|---|
| 1 | 3.3 V | VCC (or "5V") |
| 6 | ground | GND |
| 8 | GPIO 14, Pi sends | TXD (the converter's logic input) |
| 10 | GPIO 15, Pi receives | RXD (the converter's logic output) |

Terminal names vary between boards: on some, TXD and RXD are named from the
other side. If nothing comes through, swap the wires on pins 8 and 10.

Converter to the Mega STE's **Modem 1** port (9-pin male on the back; the
Atari is DTE, the same as a PC): pin 2 = receive, pin 3 = send, pin 5 =
ground. A converter whose 9-pin plug is wired like a PC (pin 2 receive,
pin 3 send) needs a crossed (null-modem) cable, female to female:

| Converter 9-pin | Mega STE Modem 1 |
|---|---|
| 2 | 3 |
| 3 | 2 |
| 5 | 5 |

Three jumper wires with these connections do the same job.

## Set up the Pi

1. Free the serial port from the login console: in `sudo raspi-config`,
   Interface Options, Serial Port: login shell **no**, serial hardware
   **yes**. Reboot. (By hand: remove `console=serial0,...` or
   `console=ttyAMA0,...` from `/boot/firmware/cmdline.txt` and disable
   `serial-getty@ttyAMA0`.)
2. Make sure your user is in the `dialout` group.
3. Copy this repository's `pi-feeder/` and `utils/sim/` to the Pi, keeping
   the layout (or copy `esp32sim.py` and `adsbproto.py` into `pi-feeder/`).
4. Optional: put the `.MAP` files in `pi-feeder/maps/` so ADSB.PRG can
   load other maps from the feed. Without them the simulator looks in
   `dist/pack/` and `dist/` of the repository.
5. Optional: `pip install pyserial`. Without it the simulator uses termios.

## Run it

    pi-feeder/flightradar            # live traffic until Ctrl-C, one line per update
    pi-feeder/flightradar --replay   # a recorded scene, no internet needed
    pi-feeder/flightradar -q         # quiet

Start ADSB.PRG on the Atari first or after: it finds the feed by itself.
ADSB.PRG talks on Modem 1 at 19200 baud.

Settings come from the environment:

- `FLIGHTRADAR_PORT`: the serial port (default `/dev/ttyAMA0`).
- `FLIGHTRADAR_LOCK`: an optional lock file. Set it to the same file as any
  other program that uses the port, so the two never run together.

adsb.lol has several servers, and one may accept connections and then send
nothing. The script uses only the servers that complete a TLS handshake
within a few seconds, and checks again every ten minutes.

