# Research: the Apple II monitor flight tracker

Date: 2026-12-11. Backlog row B-111.

## Sources, and what could not be read

- Read: CircuitDigest's article, "This 1986 Apple II Monitor Is Now a Live
  Flight Tracker, Driven by an ESP32 and Two Wires"
  (https://circuitdigest.com/news/this-1986-apple-ii-monitor-is-now-a-live-flight-tracker-driven-by-an-esp32-and-two-wires).
- Not read: the maker's own post on Reddit (r/esp32, user
  Virtual-Bet-4566). The article links to it, but Reddit refuses automated
  fetches. A web search found no source repository, Hackaday page or blog
  for this build.

So this page rests on one secondary article. The questions the row asked
about feed handling (poll interval, rate limits, filters, fields kept),
symbols, labels and redraw strategy are **not answered**: the article does
not say.

## What it is

- Hardware: an ESP32-WROOM-32 drives a 1986 Apple II green-phosphor
  monochrome monitor directly. The ESP32's 8-bit DAC on GPIO25 makes
  composite video with sync in software, into the monitor's RCA input
  (signal and ground: "two wires").
- Firmware: PlatformIO and Arduino-ESP32; a composite video driver draws a
  320x200 frame.
- Data: live positions from "online ADS-B feeds" (not named), over Wi-Fi;
  aircraft photos from Planespotters.net.
- Screens: a radar view and a map view, a flight detail page (route,
  altitude, speed), zoom, and a lock-on to one flight. Later additions:
  rain radar, local weather and traffic pages.
- Settings: a web page served by the ESP32.
- The maker names two hard parts: fitting the frame buffers and live data
  into the ESP32's RAM, and data updates disturbing the video timing.

## Compared with ADSB.PRG

| Topic | Apple II tracker | ADSB.PRG |
|---|---|---|
| Who draws | The ESP32 does network and video | The ESP32 does network and JSON; the Atari draws |
| Screen | 320x200, one colour | ST Low 320x200 in 16 colours, Medium 640x200, High 640x400 mono |
| Views | Radar and map | Flat map only (the user's choice) |
| Detail | A flight page: route, altitude, speed | The side panel: callsign, type, registration, altitude, speed, track, vertical speed, squawk, From/To route |
| Zoom | Yes | `+`/`-`, 25-320 km; airport list with `M` |
| Follow one aircraft | Lock-on | Select by click; the view does not follow it |
| Set-up | Web page on the ESP32 | On the Atari itself (`W`, `S`); no phone or browser needed |
| Extras | Photos, weather, rain radar | None; maps from the ESP32 (`P`) |

The same limits (little memory and few pixels) show in both builds. The
article gives no technique that ADSB.PRG lacks for slimming data,
legibility or redraw. Our measured approach (map cached in a layer,
copied under each frame, labels in their own plane) is documented in the
project notes and t_speed.

## Ideas worth taking

1. **Follow the selected aircraft (lock-on).** Keep the view centred on
   the selected aircraft as it moves. On the Atari a pan redraws the map
   layer (about 0.94 s in ST Low), so move the view only when the aircraft
   nears the edge, not on every update. New row **B-117**, 4 h.

Not taken, with reasons: aircraft photos (no JPEG decoding or memory for
it on a 68000, and a third-party image service); weather and rain radar
(outside the project's goal); a radar view (the user chose the flat
map); web set-up (the Atari already does the set-up, by the user's design).
