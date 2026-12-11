# Maps served by the ESP32 (B-100)

Research and user interview, 2026-09-28. Question: keep the maps on the
ESP32 (and in esp32sim) instead of on the Atari's floppy, and could that
cover the whole planet?

## Interview answers (the user's)

| Question | Answer |
|---|---|
| Why | The whole planet; no files needed on the Atari; easy map updates; map updates over WiFi later |
| First load of a new country | Under 15 s, meaning the overview is on screen and usable; zoom detail streams in behind it |
| Serial link | Modem 2 (SCC) at 115200 preferred; fallback 38400 on Modem 1 (MFP); backup 19200 as today |
| Atari storage | Hard disk: cache downloaded maps there |
| Choosing a place | Rudimentary world map > region > country, then load that country's map |
| ESP32 storage | A 16 MB module (WROOM-32E N16) |
| Map updates over WiFi | From GitHub releases |
| What a country map is | The country and its surroundings, like SWEDEN.MAP (files overlap) |
| .MAP files on the Atari's disks | Keep working (no ESP32, demo mode, Hatari without the simulator) |

## Measured and estimated sizes

- Natural Earth 10m land and lakes: 609 027 vertices worldwide, 62 490 in
  SWEDEN.MAP's region, a factor of 9.7. SWEDEN.MAP is 320 KB of which
  ~260 KB is vector data, so **the planet at SWEDEN.MAP's detail is
  about 2-3 MB** (the Nordic coast is denser than most, so nearer 2), plus
  ~120 KB for the world's ~4000 airports with scheduled service. As
  overlapping country maps (each with its surroundings), roughly 2-3x
  that: **5-8 MB**.
- ESP32: the firmware is 0.95 MB. A 4 MB module leaves ~1.5 MB for files
  (default partitions) or ~2.8 MB without OTA: too small. **16 MB leaves
  ~13 MB** for LittleFS with two OTA slots: the whole planet as country
  maps fits.
- The first part of a map the Atari needs (airports, the overview
  picture for its resolution, the overview vectors): SWEDEN.MAP 91 KB
  with all three pictures, **~70 KB for one resolution**; EUROPE.MAP about
  the same.

## The link decides the load time

| Link | KB/s | First part (~70 KB) | Rest of SWEDEN.MAP (~250 KB) |
|---|---|---|---|
| 19200, Modem 1 (today) | 1.9 | 37 s | 2.2 min |
| 57600, Modem 2 (SCC; built, Sprint 25) | 5.7 | **12 s** | 44 s |
| 115200, Modem 2 (SCC, to verify on hardware) | 11.5 | 6 s | 22 s |
| Floppy (for comparison) | 21.7 | 3 s | 12 s |
| Atari hard disk cache | 100+ | < 1 s | 3 s |

57600 and 115200 on Modem 2 meet "overview under 15 s" on a first load.
Once a map is cached on the hard disk, every later visit loads in about a
second.

Corrections found while building the link (Sprint 25): Modem 1's MFP
cannot go past 19200 (timer D is already at its fastest there; more
needs a hardware mod such as RSVE), so Modem 1 stays at 19200. Modem 2
runs at 57600 (the SCC's 3.672 MHz RTxC divided by 64) with its own
receive interrupt; 115200 loses about one byte in 400 under Hatari, which
does not emulate the SCC's 3-byte receive FIFO, so it waits for a test
on the real machine (B-109, U-05).

## Pros and cons

**For the ESP32 as map store**
- One ESP32 holds the planet (16 MB); the Atari needs only ADSB.PRG.
- Maps update on the ESP32 (flash, later over WiFi) without new disks.
- The ESP32 knows where the traffic is and can offer the right country.
- The simulator serves the same files from a folder: Hatari tests stay
  easy.

**Against, or costs**
- The link is 10x slower than a floppy at 19200: a faster link (new
  cable to Modem 2 and a new serial driver) is part of the price.
- A new protocol part: listing and fetching maps, in chunks with CRCs,
  resumable, interleaved with traffic (the updates must keep flowing
  during a download).
- Map building grows from two maps to ~200 countries: big countries
  (Russia, Canada, USA, China, Brazil, Australia) exceed int16 at 100 m
  (+-3276 km) and need 200-400 m units or several maps.
- A 16 MB ESP32 module to buy; the wiring guide changes for Modem 2.
- The hard disk cache needs a version check so updated maps replace old
  ones.

## Recommended design

1. **Link first.** An SCC driver for Modem 2 at 115200 (direct SCC
   programming, TOS 2.06 has no rate above 19200), negotiated at start:
   the Atari asks for the fastest rate both sides handle
   (CMD_SETBAUD), falling back to 38400 on the MFP, then 19200.
2. **Map transfer protocol (v4).** CMD_MAPLIST (regions and countries
   with id, name, size, version), CMD_GETMAP (id, section range), MAPDATA
   frames of ~1 KB with section id and offset, CRC per frame, resumable;
   sent between traffic updates, never holding them up more than a frame.
   Sections go in the order the Atari needs them (points, the picture for
   its resolution, overview, then the detail levels), which the .MAP v2
   layout already follows.
3. **ESP32 map store.** A 16 MB partition table (two OTA slots, ~13 MB
   LittleFS), country maps as .MAP v2 files plus an index; esp32sim serves
   a folder of the same files.
4. **Atari.** The map picker: a rudimentary world map (a small WORLD.MAP
   in the store) > region > country list; the download reuses
   map_open/map_step's progressive loading; cached as MAPS\<id>.MAP on the
   drive ADSB.PRG runs from, with the version in the index; local .MAP
   files keep working.
5. **Map packs.** A generalised maker (mksweden/mkeurope into one
   `mkcountry.py`) that builds every country with its surroundings, picks
   the unit so the map fits int16, and packs the store image; published
   as a GitHub release. Later: the ESP32 fetches new packs over WiFi.
