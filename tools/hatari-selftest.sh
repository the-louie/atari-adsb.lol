#!/usr/bin/env bash
# Proves the headless Hatari harness: build atari-prg/tests/selftest.S, run it under
# EmuTOS, and check the file it wrote.
set -euo pipefail
cd "$(dirname "$0")/.."
CROSS="${CROSS:-m68k-linux-gnu-}"
mkdir -p build
"${CROSS}gcc" -m68000 -c atari-prg/tests/selftest.S -o build/selftest.o
vlink -b ataritos -o build/SELFTEST.PRG build/selftest.o
tools/hatari-run.sh -v 1000 -o build/selftest-out build/SELFTEST.PRG
if [ "$(cat build/selftest-out/OUT.TXT 2>/dev/null)" = OK ]; then
    echo "hatari selftest: PASS"
else
    echo "hatari selftest: FAIL (no C:\\OUT.TXT)" >&2
    exit 1
fi
