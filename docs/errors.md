# Error codes

Every error ADSB.PRG shows starts with `ERR: xx`, a two-digit hex id, in
the status line or the dialog it belongs to; errors the ESP32 (or
esp32sim) reports come the same way in its STATUS text. The first digit
says where to look:

- `0x` the Atari, the link and the program
- `1x` the map file
- `2x` the feed: adsb.lol, as fetched by the ESP32 or esp32sim
- `3x` WiFi
- `4x` commands the ESP32 refused

`tools/check-errors.py` (part of `make test`) checks that every code in
the sources has a row here and that every row is used.

| ID | Name | Shown | Reason | Fixes / troubleshooting |
|---|---|---|---|---|
| 01 | NO ESP32 | status line, right | Nothing answered on Modem 1 (three probes a second apart at start, then one every 10 s). | Check the ESP32 is powered and flashed, and the MAX3232 cable is in **Modem 1** (9-pin, rear), not Modem 2. TxD/RxD crossed? Try the wiring guide's loop-back test. In Hatari: esp32sim must be running, with `--file-in`/`--file-out` pointing at the ESP32.IN/OUT next to ADSB.PRG. |
| 02 | PROTOCOL | status line | The ESP32 (or esp32sim) speaks another protocol version than ADSB.PRG; its frames are ignored. | Use ADSB.PRG, the firmware and esp32sim.py from one build (`make share` lays them out together); reflash the ESP32. |
| 03 | BAD FRAME | status line | A frame with a good checksum but a length this program cannot read. | Same as 02: mismatched builds. If it repeats with matching builds, report it with the esp32sim log (`-v`). |
| 04 | NO ANSWER | settings dialog | The ESP32 did not answer the settings request. | See 01; the ESP32 may be restarting (wait 10 s). |
| 05 | SCREEN | text, at start | The desktop is in a resolution the program cannot draw (not ST Low, Medium or High). | Switch to ST Low, Medium or High in the desktop's Set Video, then start again. |
| 10 | NO MAP | text, at start | No `.MAP` file in the folder of ADSB.PRG, no ESP32 answered with a map (its map store is empty, or it is not connected), and no copy in `MAPS\`. | Connect the ESP32 with maps on it (`make esp32-maps`, `pio run -t uploadfs`), or copy SWEDEN.MAP (or EUROPE.MAP) next to ADSB.PRG. |
| 11 | MAP READ | text, at start | The map file could not be read, or it is not a map. | Copy the map again (binary mode); on a floppy, try another disk. |
| 12 | MAP DAMAGED | status line | Part of the map file is missing or damaged; the rest is shown. | Copy the map again; a truncated copy is the usual cause. |
| 13 | MAP MISMATCH | status line | The ESP32 keeps reporting another centre than the map's after being asked to follow it: it refused, or runs old firmware. | Update the firmware; check the settings dialog (S) for the ESP32's centre. |
| 20 | FEED ERROR | status line, right | The ESP32's last fetch from adsb.lol failed; the status line's message (21-24) says why. Aircraft stop updating. | See the code on the left; it clears itself once a fetch works ("Feed restored"). |
| 21 | RATE LIMIT | status line | adsb.lol answered HTTP 429, too many requests. It should not happen: every request to adsb.lol is at least 4 s after the one before (map updates and route lookups together). When it does, the update stops at once and nothing is asked of adsb.lol for the pause it asks for (Retry-After), or 2 minutes, times a back-off: 1x for the first 429, rising towards 5x (10 minutes) for more in a row; the gap between requests widens alike, and each answered request winds it down a step. | Wait: it clears itself (zooming does not cut the pause short; restarting esp32sim does not either). Zoom in, so one query covers the view. Several ESP32s or esp32sims on one internet connection share adsb.lol's limit: run one. |
| 22 | HTTP | status line | adsb.lol answered another HTTP error (5xx: their side). | Usually passes on its own; check https://adsb.lol in a browser. |
| 23 | NETWORK | status line | No connection to adsb.lol: DNS, TLS, timeout, or no internet behind the WiFi. | Check the WiFi network has internet; move the ESP32 closer to the access point; for esp32sim, check the PC's connection and proxy. |
| 24 | JSON | status line | adsb.lol's answer could not be read (cut off, or not JSON). | Usually a one-off; if it persists, their API may have changed: report it. |
| 30 | WIFI LOST | status line | The ESP32 lost its WiFi network and is reconnecting. | Wait; check the access point; move the ESP32 closer. |
| 31 | BAD PASSWORD | WiFi setup | The network refused the password. | Retype it (it is case-sensitive; 8-63 characters). |
| 32 | NOT FOUND | WiFi setup | The network is no longer in range. | Scan again (R); move the ESP32 closer. |
| 33 | WIFI TIMEOUT | WiFi setup | The network did not answer the connection attempt in time. | Try again; check the access point allows new devices (MAC filter). |
| 34 | WIFI FAILED | WiFi setup | Another connection failure. | Try again; restart the ESP32. The detail after the code comes from the ESP32. |
| 35 | WPA3 | WiFi setup | WPA3-only networks are not supported by the ESP32 firmware. | Enable WPA2/WPA3 mixed mode on the access point, or use another network. |
| 36 | SCAN TIMEOUT | WiFi setup | The ESP32 did not answer the network scan. | See 01; press a key to scan again. |
| 37 | CONNECT TIMEOUT | WiFi setup | The ESP32 did not report a connection result. | See 01; try again. |
| 40 | CENTRE REJECTED | status line | The ESP32 refused a centre out of range (v1 command). | The map's centre is outside -90..90 / -180..180, or the range over 200 km: a broken map file (see 12). |
| 41 | AREA REJECTED | status line | The ESP32 refused an area out of range. | The radius must be 10-1000 km; report it if it comes from a normal view. |
| 42 | ROUTE MALFORMED | status line | A route request the ESP32 could not read. | Mismatched builds (02); report it otherwise. |
| 43 | FILTER MALFORMED | status line | An airport filter request the ESP32 could not read. | Mismatched builds (02); report it otherwise. |
| 44 | UNKNOWN COMMAND | status line | The ESP32 got a command it does not know. | The firmware is older than ADSB.PRG: reflash it (02). |
| 45 | MAP UNKNOWN | status line | A map request for a map the ESP32 does not have (the list changed), or past its end. | The map list is asked again at the next start; if it repeats, the ESP32's map store may be damaged: upload it again (`pio run -t uploadfs`). |
