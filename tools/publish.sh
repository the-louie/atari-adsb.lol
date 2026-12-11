#!/usr/bin/env bash
# Lay out a build for the user's machine (the Samba share by default):
#
#   atari-prg/        ADSB.PRG, SWEDEN.MAP, EUROPE.MAP, ADSB.ST, HELLO.PRG, rs232.cfg:
#                     Hatari's drive C: (rs232.cfg points it here)
#   atari-prg/src/    the program's sources
#   esp32-fw/         firmware.bin, to flash, and
#   esp32-fw/src/     the PlatformIO project (pio run -t upload)
#   utils/sim/        esp32sim.py, adsbproto.py, fixtures/
#   ERRORS.md         the error codes (docs/errors.md)
#
#   tools/publish.sh [DIR]      (make share)
# Files this script placed before are replaced; nothing else in DIR is
# touched. Without DIR the defaults come from tools/publish.local (not in
# git), a shell fragment that sets PUBLISH_DIR and PUBLISH_UNC: the folder,
# and the Windows path Hatari's rs232.cfg uses for DIR/atari-prg.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
[ -f "$root/tools/publish.local" ] && . "$root/tools/publish.local"
dest="${1:-${PUBLISH_DIR:-}}"
[ -n "$dest" ] || { echo "usage: tools/publish.sh DIR (or set PUBLISH_DIR in tools/publish.local)" >&2; exit 2; }
unc="${PUBLISH_UNC:-$dest/atari-prg}"
cd "$root"

rm -rf "$dest/atari-prg" "$dest/esp32-fw" "$dest/utils/sim"   # esp32-fw/data too
mkdir -p "$dest/atari-prg/src" "$dest/esp32-fw/src" "$dest/utils/sim/fixtures"

cp dist/ADSB.PRG dist/SWEDEN.MAP dist/EUROPE.MAP dist/ADSB.ST dist/HELLO.PRG "$dest/atari-prg/"
cp atari-prg/src/*.c atari-prg/src/*.h atari-prg/src/*.S Makefile "$dest/atari-prg/src/"
printf '[RS232]\r\nbEnableRS232 = FALSE\r\n\r\n[HardDisk]\r\nbUseHardDiskDirectory = TRUE\r\nszHardDiskDirectory = %s\r\nbBootFromHardDisk = TRUE\r\n' \
    "$unc" >"$dest/atari-prg/rs232.cfg"

# The map pack, for the ESP32 (pio run -t uploadfs) and for esp32sim
mkdir -p "$dest/esp32-fw/data"
[ -d dist/pack ] && cp dist/pack/*.MAP "$dest/esp32-fw/data/"

fw=$(ls esp32-fw/.pio/build/*/firmware.bin 2>/dev/null | head -1 || true)
[ -n "$fw" ] && cp "$fw" "$dest/esp32-fw/"
cp -r esp32-fw/src esp32-fw/platformio.ini esp32-fw/partitions16.csv "$dest/esp32-fw/src/"

cp utils/sim/esp32sim.py utils/sim/adsbproto.py "$dest/utils/sim/"
cp utils/sim/fixtures/*.json "$dest/utils/sim/fixtures/"

cp docs/errors.md "$dest/ERRORS.md"

cat >"$dest/README.txt" <<TXT
Mega STE ADS-B radar, build $(git rev-parse --short HEAD), protocol $(sed -n 's/^#define PROTO_VERSION *\([0-9]*\).*/\1/p' atari-prg/src/proto.h)

atari-prg\    Hatari's drive C: (load atari-prg\rs232.cfg in Hatari), or copy
              ADSB.PRG and SWEDEN.MAP to the Atari; ADSB.ST is a floppy image
              with both. EUROPE.MAP is all of Europe: open it with M, then M
              again (the file selector). src\ holds the program's sources.
esp32-fw\     firmware.bin; src\ is the PlatformIO project (pio run -t upload)
utils\sim\    the ESP32 simulator. With Hatari on Windows, from utils\sim:

    python esp32sim.py --fixture fixtures\sweden.json --lat 62.2 --lon 17.5 --area 700 ^
        --file-in ..\..\atari-prg\ESP32.IN --file-out ..\..\atari-prg\ESP32.OUT

Without --live the simulator replays recorded traffic (fixtures\sweden.json,
restarting every 10 minutes); with --live it serves real adsb.lol data:

    python esp32sim.py --live --lat 62.2 --lon 17.5 --area 700 ^
        --file-in ..\..\atari-prg\ESP32.IN --file-out ..\..\atari-prg\ESP32.OUT

ERRORS.md lists every "ERR: xx" code ADSB.PRG shows, with what to do.

ADSB.PRG and esp32sim.py must come from the same build: ADSB.PRG shows its
protocol on the status line at start, esp32sim prints its own, and each
warns if the other speaks another.
TXT
echo "published to $dest"
