# Research: the Commodore AIS ship tracker (AIS4CBM)

Date: 2026-12-11. Backlog row B-112. Reference set 2 from the user:
`ref2/CBM-AIS-feat.webp` (a screenshot) and the project's gallery link.

## Sources

- Read: the project page https://hackaday.io/project/207464 and its
  details and gallery pages; the repository's landing page
  https://gitlab.com/janagn/ais-cbm (GPL-3.0-or-later; nothing is copied
  from it here, only ideas compared).
- Not read: the repository README (the page loads it by script), the
  project site, the videos.
- The screenshot was read directly. The written sources do not describe
  the menus or windows, so everything about them below comes from the
  screenshot alone.

## What it is

AIS4CBM, by Ioannis Anagnostopoulos: an AIS (ships' position reports)
decoder and map for the Commodore 128 in native mode. The decoder is 6502
machine code; the user interface is in BASIC 8 on the 80-column VDC chip,
double-buffered (64 KB VDC RAM). Data came first from an AIS transponder
through an Arduino at 2400 baud. Later sources are an RS-232 cartridge
(GLink232, aiming at 38,400 baud and above) and public AIS feeds over TCP
through an Ultimate II+ cartridge. A 100 Hz timer interrupt drains the
receive buffer into the decoder. It logs raw messages and positions to
files. The author plans an ADS-B (aircraft) version next.

## The screen (from the screenshot)

- **Menu bar** at the top: AIS, VIEW, FIND, FILT, LOG, DIAG, HELP,
  RAW POS, two status lights and the date and time.
- **LIVE COUNTERS** window: messages received, stored, vessels (59/1000),
  fail, raw, pending, skipped, CRC errors, and a count per AIS message type.
- **VESSEL LEGEND** window: one colour and symbol per vessel class
  (cargo, tanker, passenger, search-and-rescue aircraft and so on).
- **Selected vessel box**, coloured, with a flag: name, MMSI (the ship's
  ID), latitude, longitude, last heard; a close box and an info button.
- Windows have close boxes and sit over the map.
- **Status line**: time, date, "Modem Connected".
- The map is land in grey, sea in white, vessels as coloured dots; a mouse
  arrow.

## Compared with ADSB.PRG

| Topic | AIS4CBM | ADSB.PRG |
|---|---|---|
| Commands | Menu bar | Single keys (`+ - L M P W S Q`), listed in the README only |
| Selected object | Floating box: name, ID, position, last heard | Side panel: callsign, type, registration, altitude, speed, track, vertical speed, squawk, route, distance, seen |
| Counters | LIVE COUNTERS window: messages, CRC errors, skipped, per type | "In feed" and "In view" in the panel; the receiver counts CRC errors and skipped bytes but nothing shows them |
| Legend | Colour per vessel class | None; three colours: aircraft, on the ground, emergency (trails: the aircraft colour for the last minute, then grey) |
| Find | FIND menu | None |
| Filter | FILT menu | A click on an airport shows only its traffic (CMD_FILTER) |
| Log | Raw messages and positions to files | None on the Atari |
| Link state | "Modem Connected", two lights | Status line text and `ERR: xx` codes |

## Ideas worth taking

1. **Link diagnostics window** (key `D`): frames received, CRC errors,
   bytes skipped while resyncing (the receiver already counts both),
   age of the last frame, update number and parts, port and baud rate.
   Helps on the real machine, where a bad cable or a wrong speed is the
   first suspect. New row **B-118**, 3 h.
2. **Find an aircraft** (key `/`): type part of a callsign or
   registration; the first match is selected and the panel shows it (with
   B-117, the view can then follow it). New row **B-119**, 4 h.
3. **Help overlay** (the ST's `Help` key): the key list on screen, so the
   README is not needed at the machine. New row **B-120**, 1.5 h with the
   legend below.
4. **Legend** in the help overlay: what the three aircraft colours and the
   trail colours mean. Part of B-120.

Not taken, with reasons: a menu bar (it costs a text row of map on every
screen, and the single keys plus a help overlay cover it); logging on the
Atari (floppy writes stall the program; the ESP32 or the Pi feeder can log
instead); colour per aircraft category (adsb.lol's `category` field would
need a protocol change and the ST Low palette has its planes allocated
already: a separate decision if wanted).
