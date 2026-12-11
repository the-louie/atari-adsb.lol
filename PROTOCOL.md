# MEGA STE ADS-B — wire & file formats

All multi-byte integers are **big-endian** (68000 native byte order).
Nothing here requires floating point on the Atari: the ESP32 pre-projects
every coordinate into signed 16-bit integers before transmission.

## Units

| Quantity | Unit                     | Type | Range            |
|----------|--------------------------|------|------------------|
| Position | decametres (10 m) E / N  | i16  | +/- 327.6 km     |
| Altitude | 25 ft                    | i16  | +/- 819,175 ft   |
| Track    | 360/256 deg ("brad")     | u8   | 0-359 deg        |
| Speed    | 4 kt                     | u8   | 0-1020 kt        |
| V/rate   | 100 ft/min               | i8   | +/- 12,800 ft/min|

Position origin is the configured centre point. +x = east, +y = north.

## Serial link

19200 8N1, no flow control, BIOS AUX device (Mega STE Modem 1 / MFP).
The link is **bidirectional**: the ESP32 streams traffic to the Atari, and the
Atari drives the ESP32's WiFi setup and configuration.

Because TOS's default AUX receive buffer is only 256 bytes, the Atari installs
its own 8 KB IOREC buffer at startup (see `serial.c`). Without this, frames are
dropped whenever a screen redraw outlasts the buffer.

### Frame

```
0      'A'
1      'D'
2      u8   protocol version (=3)
3      u8   type
4..5   u16  payload length
6..    payload
n-2..  u16  CRC-16/CCITT-FALSE over bytes [3 .. 5+len] (type, len, payload)
```

Resync rule: on bad magic or bad CRC the receiver discards one byte and
rescans. A frame is never larger than 2048 bytes.

Protocol versions: 1 was the first (AIRCRAFT2 records of 29 bytes), 3
adds registration and squawk to AIRCRAFT2 (39 bytes). A receiver frames
any version but acts only on its own, and says so when the other side
speaks another: the Atari on its status line, esp32sim in its log.

### Type 0x01 — AIRCRAFT

```
0      u8   count (0-80)
1..2   u16  data age in seconds at the host
3..    count * 25-byte aircraft records
```

### Aircraft record (25 bytes)

```
off sz  field
 0   3  icao        24-bit ICAO address (identity across updates)
 3   8  callsign    ASCII, space padded, no terminator
11   2  x           i16 east,  decametres from centre
13   2  y           i16 north, decametres from centre
15   2  alt         i16 barometric altitude, 25 ft units
17   1  track       u8  heading, 360/256 units
18   1  gs          u8  ground speed, 4 kt units
19   1  flags       bit0 on-ground, bit1 emergency, bit2 mlat,
                    bit3 climbing, bit4 descending, bit5 alt is geometric
20   1  vrate       i8  vertical rate, 100 ft/min units
21   4  actype      ICAO type designator (e.g. B738), ASCII, space padded
```

### Type 0x04 — SCAN RESULT
Reply to CMD_SCAN. Networks are pre-sorted by signal strength, best first.
```
0      u8   count (0-32)
1..    count * variable-length entries:
         i8  rssi        dBm
         u8  flags       bit0 encrypted, bit1 WPA3/unsupported-auth
         u8  ssid_len    1-32
         ..  ssid        UTF-8 bytes, not terminated
```

### Type 0x05 — WIFI RESULT
Reply to CMD_CONNECT, sent once the attempt settles.
```
0      u8   status  0 ok, 1 bad password, 2 SSID not found,
                    3 timeout, 4 other failure
1..4   u32  IPv4 address (0 unless status==0)
5..    ASCII detail for the Atari to display (may be empty)
```

### Type 0x06 — CONFIG
Reply to CMD_HELLO / CMD_GETCONFIG. Tells the Atari what to show on startup.
```
0      u8   state   0 no-wifi, 1 connecting, 2 online, 3 fetch-error
1..4   i32  lat0 * 1e6
5..8   i32  lon0 * 1e6
9..10  u16  range in decametres
11..14 u32  IPv4 address
15     u8   ssid_len
16..   ssid bytes
..     u16  area radius in km (v2; absent from v1 senders, 0 = no area set)
```

### Type 0x07 — AIRCRAFT2 (v2)
One part of a traffic update. The ESP32 sends it instead of AIRCRAFT once
the Atari has set an area with CMD_SETAREA. An update of N aircraft is
split into ceil(N / 50) parts with the same update number; the Atari
replaces its picture when it has seen the last part (an update with no
aircraft is one part with count 0). Positions are latitude/longitude, and
the Atari projects them itself for whatever view it shows.
```
0      u8   part (0-based)
1      u8   parts in this update (>= 1)
2..3   u16  update number (wraps)
4..5   u16  data age in seconds at the host
6      u8   count in this part (0-50)
7..    count * 39-byte records
```

Record v2 (39 bytes):
```
off sz  field
 0   3  icao        24-bit ICAO address
 3   8  callsign    ASCII, space padded
11   4  lat         i32 degrees * 1e6
15   4  lon         i32 degrees * 1e6
19   2  alt         i16 barometric altitude, 25 ft units
21   1  track       u8  heading, 360/256 units
22   1  gs          u8  ground speed, 4 kt units
23   1  flags       as in the v1 record
24   1  vrate       i8  vertical rate, 100 ft/min units
25   4  actype      ICAO type designator, ASCII, space padded
29   8  reg         registration (adsb.lol "r"), ASCII, space padded
37   2  squawk      u16 the four octal digits read as a decimal number
                    (squawk 7700 -> 7700); 0xFFFF when none
```
A full part is 6 + 7 + 50 * 39 + 2 = 1965 bytes.

### Type 0x02 — STATUS
ASCII text, shown on the Atari status line (max 64 bytes). An error
starts "ERR: xx " with its id from `docs/errors.md` (e.g. "ERR: 21 Feed:
HTTP 429, rate-limited"); the Atari shows the text as it comes.

### Type 0x03 — HELLO
Sent by the host on connect: centre lat/lon and range, so the Atari can
verify the loaded .MAP matches the feed.
```
0..3   i32  lat0 * 1e6
4..7   i32  lon0 * 1e6
8..9   u16  range in decametres
```

## Atari to ESP32 commands

Identical framing, with type codes from 0x80 up. The ESP32 answers every
command, so the Atari can always show a definite outcome rather than hanging.

### Type 0x80 — CMD_HELLO
No payload. Answered with CONFIG (0x06). Sent on Atari startup; also used to
detect whether an ESP32 is attached at all (Atari retries a few times, then
falls back to offline mode).

### Type 0x81 — CMD_SCAN
No payload. Answered with SCAN RESULT (0x04) within about 5 seconds.

### Type 0x82 — CMD_CONNECT
```
0      u8   ssid_len (1-32)
1..    ssid bytes
..     u8   pass_len (0-63, 0 for an open network)
..     pass bytes
```
The ESP32 stores the credentials in NVS **only after** a successful
association, so a failed attempt never overwrites a working network.
Answered with WIFI RESULT (0x05).

### Type 0x83 — CMD_SETCENTER
```
0..3   i32  lat * 1e6
4..7   i32  lon * 1e6
8..9   u16  range in decametres (max 20000 = 200 km)
```
Answered with CONFIG (0x06). Persisted to NVS.

### Type 0x86 — CMD_SETAREA (v2)
```
0..3   i32  lat * 1e6   centre of the area to track
4..7   i32  lon * 1e6
8..9   u16  radius in km (10-1000)
```
The ESP32 tracks every aircraft within the radius (merging several
adsb.lol queries when the radius exceeds one query's reach) and from then
on sends AIRCRAFT2. Answered with CONFIG (0x06), whose centre and area
radius show the new area. Persisted to NVS.

### Type 0x87 — CMD_ROUTE
Where one flight comes from and goes to, for the aircraft the user
selected. The position helps the lookup tell same-callsign flights apart.
```
0..7   callsign   ASCII, space padded
8..11  i32  lat * 1e6
12..15 i32  lon * 1e6
```
Answered with ROUTE (0x08), once the lookup is done (a second or two).
The ESP32 asks adsb.lol's route service (`POST /api/0/routeset`) and,
when that answers nothing, adsb.im's (the same API).

### Type 0x08 — ROUTE
```
0..7   callsign   as asked
8..11  from       IATA code of the first airport, space padded; spaces when unknown
12..15 to         IATA code of the last airport (multi-leg routes: the final one)
16     u8   flags  bit 0 known, bit 1 plausible (the position fits the route)
17..20 i32  from lat * 1e6   the first airport's position (when known)
21..24 i32  from lon * 1e6
25..28 i32  to lat * 1e6     the last airport's position
29..32 i32  to lon * 1e6
```
Receivers accept the first 17 bytes alone (no positions) too.

### Type 0x88 — CMD_FILTER
Only the traffic of one airport: from then on, updates carry only the
aircraft whose route starts or ends there. Aircraft with no known route
are left out while a filter is set.
```
0..3   IATA code, space padded; all spaces: no filter (every aircraft)
```
Answered with STATUS (0x02): "Showing ARN only" or "Showing all
aircraft", and a fresh update follows at once. The ESP32 looks routes up
for the callsigns it has not seen, many a request (routeset takes a list
of planes), and keeps them. Not persisted: a restart shows every aircraft.

### Type 0x89 — CMD_SETBAUD
The link rate the Atari wants next (map downloads need more than 19200).
```
0..3   u32  baud: 19200, 38400, 57600 or 115200
```
Answered with BAUD (0x09) **at the old rate**; then the ESP32 switches.
The Atari switches when the answer arrives and sends CMD_HELLO at the
new rate. Both sides fall back to 19200 on their own:
- the ESP32 when no valid frame arrives within 2 s of switching, or when
  16 bytes of garbage arrive without a frame at a faster rate (the Atari
  restarted and probes at 19200);
- the Atari when 4 KB of garbage arrive without a frame, or nothing at
  all for 2 minutes (the ESP32 did not follow, or restarted at 19200).
Links start at 19200. ADSB.PRG asks for 57600 on Modem 2 (the SCC) and
nothing on Modem 1 (the MFP stops at 19200). Older firmware answers "ERR: 44 Unknown command":
the Atari then stays at 19200.

### Type 0x09 — BAUD
```
0..3   u32  the rate the ESP32 switches to after this frame; 0 refused
```

### Type 0x8A — CMD_MAPLIST
The maps the ESP32 holds (its map store; esp32sim: a folder).
```
0..1   u16  first entry wanted (0 for the start of the list)
```
Answered with MAPLIST (0x0A), up to 16 entries from `first` on.

### Type 0x0A — MAPLIST
```
0..1   u16  total maps in the store
2..3   u16  first: the index of the first entry below
4      u8   n entries, then n times:
       u16  id (for CMD_GETMAP; the index in the store's order, by name)
       u32  size in bytes
       u32  CRC-32 of the file (zlib's): a copy with the same CRC is the same map
       u8   name length (0-40), then the name, Atari character set
```

### Type 0x8B — CMD_GETMAP
One window of a map file. The Atari asks for the next window when the
last one is in, so its receive buffer never overflows during a redraw.
```
0..1   u16  id (from MAPLIST)
2..5   u32  offset
6..7   u16  length, at most 4096 (cut at the end of the file)
```
Answered with MAPDATA (0x0B) frames covering the window in order, then
nothing more. A frame lost to a CRC error leaves a gap: the Atari asks
again from the first byte it lacks. An unknown id or an offset past the
end is answered with "ERR: 45" (STATUS).

### Type 0x0B — MAPDATA
```
0..1   u16  id
2..5   u32  offset of the first data byte in the file
6..    data, up to 1024 bytes
```
Traffic frames may come between MAPDATA frames.

### Type 0x84 — CMD_GETCONFIG
No payload. Answered with CONFIG (0x06).

### Type 0x85 — CMD_FORGET
No payload. Clears stored credentials and returns to the no-wifi state.
Answered with CONFIG (0x06).

## Map file (`*.MAP`)

Written by `mkmap.py`, copied to the Atari next to the .PRG.
Coastlines and lakes, already projected and clipped around the centre.

```
0..3    'A','M','A','P'
4       u8   version (=1)
5       u8   flags (bit0: contains lakes)
6..9    i32  lat0 * 1e6
10..13  i32  lon0 * 1e6
14..15  u16  range in decametres
16..17  u16  polyline count
18..    polylines
```

Each polyline:
```
0..1    u16  point count (>= 2)
2..     point count * (i16 x, i16 y)   decametres from centre
```

Optional trailer after the last polyline (readers that do not know it
stop at the polyline count and never see it):
```
0..3    'N','A','M','E'
4       u8   length (0-40)
5..     display name, Atari character set (code page 437 for å ä ö)
```

### Map file v2

For maps too large for 10 m units (the whole of Sweden) and for filled
drawing. Every 16-bit field sits at an even offset so the 68000 reads the
data in place. v1 files stay valid.
```
0..3    'A','M','A','P'
4       u8   version (=2)
5       u8   flags (unused, 0)
6..9    i32  lat0 * 1e6
10..13  i32  lon0 * 1e6
14..15  u16  unit in metres (10 or 100)
16..17  u16  range: centre to the top of the default view, in map units
18..19  u16  section count
20..    sections
```

Each section:
```
0       u8   kind: 1 land polygons, 2 lake polygons, 3 border lines,
                   4 named points, 5 coastlines (shores of land and lakes),
                   6 picture
1       u8   level: 0 every zoom, 1 overview only, 2 detail only,
                   3 detail views reaching past 150 km (centre to top),
                   4 detail views within 150 km
2..3    u16  reserved (0)
4..7    u32  payload length in bytes (even)
8..     payload
```

Polygons (kinds 1, 2): u16 polygon count, then each polygon:
```
0..1    u16  ring count (>= 1; even-odd fill across its rings)
2..9    i16  bounding box: min x, min y, max x, max y
10..    rings: u16 point count, then that many (i16 x, i16 y)
```

Lines (kinds 3, 5): u16 line count, then each line:
```
0..7    i16  bounding box: min x, min y, max x, max y
8..9    u16  point count
10..    points
```
Polygons are cut into tiles (100 km at the detail level) so a view can
skip most of them by their bounding boxes; the tile edges are not shores,
so shores come separately as coastlines (kind 5), in short runs with
their own bounding boxes.

Named points (kind 4): u16 count, then each:
```
0       u8   type: 1 airport, 2 city
1       u8   name length (0-30)
2..5    i16  x, i16 y
6..     name (ASCII / Atari character set), padded to an even length;
        airports: the IATA code, a space, then the airport's name
```

Picture (kind 6): the default view pre-drawn for one resolution, so the
Atari only unpacks it (fill and outlines as `atari-prg/src/mapview.c` draws
them, without the markers). u16 count (1), then:
```
0..1    u16  resolution: 0 ST Low, 1 ST Medium, 2 ST High
2..3    u16  width in pixels (the screen width)
4..5    u16  height in pixels (the map area above the status line)
6..9    i16  kx, ky: the view's scale (mapview_t), centre at the map centre
10..    the rows as screen memory holds them (16-pixel groups, a word per
        plane), run-length packed by group: i16 n >= 0 then n+1 groups as
        they are; n < 0 then one group repeated 1-n times
```
The Atari uses it only when the view matches all of these exactly.

The Atari reads a v2 file front to back and draws as soon as it has the
named points and the picture for its screen, so writers put those
sections first (`utils/maps/mksweden.py` does); the rest follows while the
first view is shown.

Optional NAME trailer as in v1, after the last section.
