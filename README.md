# Mega STE ADS-B radar

> **Work in progress.** This is a quick hack, not a finished product. Pull
> requests are welcome.

Live aircraft on an Atari Mega STE, FlightRadar24-style, from
[adsb.lol](https://adsb.lol).

An ESP32 does the internet work — HTTPS and JSON — and feeds the
Atari a compact binary stream over RS-232. The Atari renders a coastline map
with live traffic, and doubles as the ESP32's setup UI: it lists WiFi networks
and takes the password, so the ESP32 needs no phone or browser.

    adsb.lol  --HTTPS/JSON-->  ESP32  --RS-232 19200-->  Mega STE
                                                          coastline map
                                                          + live traffic
                                                          + WiFi setup UI

## Why this split

TLS on an 8 MHz 68000 is not realistic, and a 25-100 KB JSON response is far
too much for it to parse. So the ESP32 reduces each aircraft to a 39-byte
fixed-width record (position as latitude and longitude, altitude, speed,
track, callsign, type, registration, squawk) and sends a traffic update in
parts of up to 50 aircraft. The Atari tells the ESP32 which area to track,
and projects the positions itself for whatever view it shows, in integer
arithmetic only: a cosine table and 16-bit multiplies, never a
floating-point operation. Wire format: `PROTOCOL.md`.

## Layout

    atari-prg/src/       TOS program: freestanding C, no libc, own trap wrappers
    esp32-fw/       PlatformIO firmware: WiFi, HTTPS, JSON -> binary framing
    utils/sim/       mkmap.py (Natural Earth -> .MAP) + desktop simulator
    pi-feeder/   flightradar: the live feed from a Raspberry Pi instead of an ESP32
    toolchain/   setup-linux.sh / setup-macos.sh
    dist/        built ADSB.PRG and .MAP files

## Using it

### Build

On a Linux build box (`toolchain/setup-linux.sh` installs the toolchain):

    ./toolchain/setup-linux.sh      # once: m68k gcc, vlink, Hatari, PlatformIO
    make                            # dist/ADSB.PRG and dist/HELLO.PRG
    make test                       # everything, about 2 minutes

### Put it on the Atari

`make` also writes `dist/ADSB.ST`, a 720 KB floppy image with ADSB.PRG
and SWEDEN.MAP (364 KB used). In Hatari, insert it as disk A: (F12,
Floppy disks); for the Mega STE, write it to a double-density disk with
any .ST image tool. Open drive A: on the desktop and run `ADSB.PRG` in
ST Low, Medium or High: Sweden is on screen about 3.4 s after the program
has loaded, and the rest of the map follows while you watch (about 20 s,
needed before zooming in). From a hard disk or a GEMDOS folder, copy
`dist/ADSB.PRG` and `dist/SWEDEN.MAP` into one folder and run it there.

`dist/SWEDEN.MAP` (324 KB) is the main map: all of Sweden and the
neighbours in view, with land, lakes, borders, cities and every Swedish
airport, drawn Empire-style. With it in the folder the program starts on
the whole country; M lists its 38 airports with scheduled flights and
goes to one at 200 km. `dist/STHLM.MAP` (Stockholm city, coastline only)
is an older kind of map. Without SWEDEN.MAP and with more than one map in
the folder, the GEM file selector opens at start; M, then M again in the
airport list, opens it any time. The map's name is shown in the status
line. `make maps` rebuilds SWEDEN.MAP and EUROPE.MAP.

Any country can be a map too, with its surroundings, its largest cities
and its airports with scheduled service:

    cd utils/maps
    python3 mkcountry.py --list          # the ISO codes, by region
    python3 mkcountry.py NO -o NORWAY.MAP

Big countries get coarser map units (Russia 200 m) so they still fit the
Atari's 16-bit coordinates; each builds in a few seconds.

Ready-made maps of 18 countries and the world (2.3 MB) are in the map pack on the
[releases page](https://github.com/the-louie/atari-adsb.lol/releases).

`dist/EUROPE.MAP` (433 KB) covers Europe from 12 W to 32 E and 35 N to
71 N at the same detail, with its 254 large airports and the capitals.
Copy it next to ADSB.PRG and open it with M, then M again (the file
selector); it fits a double-density floppy with the program.

![Sweden, ST Low](docs/screens/sweden-low.png)
![Stockholm-Arlanda at 200 km, ST Low](docs/screens/arn-low.png)

The same in ST Medium ([Sweden](docs/screens/sweden-med.png),
[Arlanda](docs/screens/arn-med.png)) and ST High
([Sweden](docs/screens/sweden-high.png), [Arlanda](docs/screens/arn-high.png)).
Aircraft leave dot trails: the last minute in their own colour, the four
before in grey.

### A map for another place

    cd utils/maps
    ./mkmap.py --lat 57.7089 --lon 11.9746 --range 200 -o ../../dist/GBG.MAP

The first run downloads Natural Earth coastlines and lakes. File names
must be 8.3 for TOS. Aircraft positions are relative to the ESP32's
centre, so the Atari is in charge: it tells the ESP32 which area to track
(the view's centre and a radius covering the view, updated whenever the
view moves or zooms), and projects the aircraft itself. The status line says "Centring the ESP32 on
the map" for a moment; only if the ESP32 refuses does "MAP MISMATCH" stay.

### First start

With the ESP32 wired to Modem 2 or Modem 1 (`docs/wiring.html`) and
running, the program says hello to it: on Modem 2 first, then Modem 1,
taking turns until one answers (the Settings dialog, S, shows which). A new ESP32 has no WiFi, so the setup dialog
opens: pick a network with the arrow keys and Enter, type the password
(Tab shows it), and wait for "Connected". The ESP32 keeps the network, so
the next start goes straight to the map.

Without any .MAP file next to it, ADSB.PRG gets its map from the ESP32
(or esp32sim, which serves `dist/`): it finds the ESP32, asks for its map
list and downloads the first map, showing the overview as soon as that
part is in (~7 s at 57600 baud on Modem 2) while the rest streams in
("Map from the ESP32: 45% in"; zooming waits until it is whole). A copy
goes to `MAPS\` next to the program, and the next start reads the copy.
Without an ESP32, a copy in `MAPS\` is used.

If nothing answers on either port the program offers **demo mode**: 3-7
made-up aircraft cross the map. It keeps listening, and switches to live
traffic when an ESP32 answers.

### Keys

| Key | |
|---|---|
| `Help` | The keys and what the colours mean (aircraft, on the ground, emergency, trails, route); any key closes it |
| `+` / `-` | Zoom in / out (25-320 km from the centre to the top edge) |
| `D` | Link counters: frames received, bad CRCs, bytes skipped while resyncing, age of the last frame, the last update's number and part, port and baud rate; D or Esc closes it |
| `/` | Find an aircraft: type part of its callsign or registration (any case), Enter selects the first match and shows it in the panel; off the view or on the whole map, the view moves to it (200 km). Esc closes the box |
| `F` | Follow the selected aircraft: the view re-centres on it when it comes within a quarter of the view from an edge (a pan redraws the map, about a second at 8 MHz, so not on every update). F again, Esc, a click on the map or the aircraft leaving the feed ends it |
| `L` | Every aircraft labelled, or (the default) only the one under the mouse |
| `M` | Go to an airport: a list of the airports in the map (Enter goes there at 200 km); M again in the list, or a map without airports: the GEM file selector over the `.MAP` files |
| `P` | Pick a map from the ESP32: the world with its regions (its WORLD.MAP), Enter on a region lists its countries, Enter on one loads it: from `MAPS\` if a copy is there, else downloaded, the overview first. Esc goes back. The ESP32 needs a map pack (`make mappack`, `make esp32-maps`, `pio run -t uploadfs`); esp32sim serves `dist/pack/` |
| `W` | WiFi setup |
| `S` | Settings: network, address, centre, range; change or forget the network |
| `Q` / `Esc` | Quit |

In dialogs: arrow keys move, Enter chooses, Esc goes back, R rescans.

### Mouse

The arrow appears when the mouse moves.

| Button | |
|---|---|
| Left on an aircraft | Select it (zoomed in only): the panel shows its details, with From and To ("..." while it is looked up, "n/a" for private aircraft flying under their registration, which have no route, ??? when unknown); it is drawn alone with its path: its last five minutes before the click, then every position since (up to 256); with a known route, a pink line from the departure airport to that path and a blue one on to the destination |
| Left | Re-centre the view there, same zoom |
| Left on an airport | Centre on it and show only the flights from or to it (the ESP32 looks their routes up; the status line says "Showing ARN only"); again on the same airport: every aircraft |
| Left twice | Zoom in a step there (500, 320, 200, 100 ... km); on an airport, straight to the second-closest step (50 km on SWEDEN.MAP) with the airport centred |
| Right | Zoom out a step (from 500 km: the whole map) |
| X on the details | Close them |
| Right twice | Back to the whole map |

A single click acts after 0.3 s, once it is clear no second one follows. Pointing at an airport's red square shows its code and name.

A new view takes a second or two to draw; meanwhile the status line says "Drawing map..." and, zooming in, a white rectangle shows the area the new view will cover.

The ESP32 follows: it tracks the area of whatever view is shown.

The left quarter of the screen is a panel: with an aircraft selected it
shows its callsign, hex, type, altitude, vertical rate, speed, track,
position, distance from the view's centre and seconds since last seen
(a click on open map or a right click clears it); with nothing selected
it shows the airspace in view, the aircraft in the feed and in view and
the 12 highest (flight, type in Medium and High, flight level, speed in
Medium). FL is the flight level: pressure altitude in hundreds of feet,
so FL350 is 35 000 ft; GND is on the ground.

On the whole-country view, aircraft are magenta dots at the head of their
trails and airports small red squares (white in ST Medium), without names; zoomed in, the
arrows and IATA codes come back, the squares staying red. An aircraft's label (callsign and
altitude) shows while the mouse points at it, within 2 pixels.

### The status line

Left: the ESP32's latest message. Right: the zoom level (Z0/6 is the whole map, Z6/6 the closest), aircraft count, data age in
seconds, and the link state: ERR: 01 (no ESP32), NO WIFI, CONNECTING, a spinner (| / - \) turning with each update when online,
ERR: 20 (feed error) or DEMO. Every error reads `ERR: xx`; [docs/errors.md](docs/errors.md)
says what each means and what to do.

### ESP32 firmware

    cd esp32-fw
    pio run -e esp32dev -t upload   # ESP32 on USB (a 16 MB module: -e esp32dev16)
    pio device monitor              # its debug log, 115200 baud

The ESP32 also keeps maps for the Atari to download (its map store):

    make esp32-maps                 # SWEDEN.MAP and EUROPE.MAP into esp32-fw/data/
    cd esp32-fw
    pio run -e esp32dev -t uploadfs # onto the board (-e esp32dev16 for 16 MB)

A 4 MB board holds ~1.5 MB of maps, a 16 MB one ~11.9 MB. The debug log
says at start how many maps it found.

### Without the hardware

`utils/sim/esp32sim.py` stands in for the ESP32 and speaks the same protocol
(it says at start whether it serves a recording, replayed every 10 minutes,
or live data with `--live`):
recorded Stockholm traffic that moves (default), or live adsb.lol
traffic with `--live`, and fake WiFi networks with `--no-wifi` (the right
password for "Hemma" is `hunter22`).

    ./esp32sim.py --fifo-in IN --fifo-out OUT   # Hatari's --rs232-in/--rs232-out
    ./esp32sim.py --serial /dev/ttyUSB0         # a real serial port
    ./esp32sim.py --pty                         # a pseudo-terminal

Hatari for Windows cannot open a COM port, so use the file feed there:
put the simulator's two files in Hatari's GEMDOS folder, next to
ADSB.PRG, start the simulator first and then the program. When ESP32.IN
exists at start, ADSB.PRG talks through those files instead of Modem 1
(the status line says "Test feed: ESP32.IN").

    python esp32sim.py --file-in D:\atari\ESP32.IN --file-out D:\atari\ESP32.OUT

Delete ESP32.IN before copying the folder to a real Atari.

The simulator prints its protocol version when it starts, then each
command it gets from the Atari and each update it sends (`-v` also shows
every frame's first bytes). ADSB.PRG shows its own version and protocol
on the status line at start ("ADSB 0.17, ... protocol 3"). The two must
come from the same build: if they do not, ADSB.PRG says "ESP32 speaks
protocol N, ADSB.PRG 3: update one" and esp32sim warns likewise, instead
of the traffic silently not showing.

## Documents

- **`PROTOCOL.md`** — wire format and `.MAP` file format.
- **`docs/errors.md`** — every `ERR: xx` code: name, reason, fixes.
- **`docs/wiring.html`** — parts list and ESP32-to-Atari wiring.
- **`pi-feeder/README.md`** — feed the Atari from a Raspberry Pi instead of
  an ESP32: wiring to Modem 1 and how to start it.

## Status

The Atari program is feature-complete and tested under Hatari (EmuTOS,
Mega STE, all three resolutions) against the simulator. It has also run
on a real Mega STE, fed with live traffic by a Raspberry Pi
(`pi-feeder/`). The ESP32 firmware has not run on real hardware yet.

## Licence

The code is under the MIT licence (`LICENSE`). Data it uses or ships comes
from others, under their own terms:

- Coastlines, lakes, borders and cities in the `.MAP` files: Natural Earth
  (public domain).
- Airports: OurAirports (public domain).
- Live and recorded traffic (`utils/sim/fixtures/`): adsb.lol; see
  [adsb.lol](https://adsb.lol) for the terms of its data.
