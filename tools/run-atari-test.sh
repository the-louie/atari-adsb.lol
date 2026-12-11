#!/usr/bin/env bash
# Run one Hatari test program and check its verdict: the program writes
# C:\RESULT.TXT whose last line is "PASS". Anything else fails, and the file
# is printed so the failing check is visible. Extra arguments are passed to
# hatari-run.sh as options (e.g. -r high).
#
# Optional companions next to atari-prg/tests/atari/<name>.c, given an I/O directory:
#   <name>.setup DIR   runs first; if it creates DIR/rs232-in, Hatari's
#                      serial port reads from it and writes DIR/rs232-out
#                      (DIR/scc-b-in likewise for Modem 2, the SCC)
#   <name>.check DIR   runs last and must exit 0 (e.g. to check rs232-out)
#   <name>.opts        extra hatari-run.sh options, e.g. "-v 30000"
#   <name>.teardown DIR  always runs at the end, pass or fail (stop helpers)
#   <name>.files       repo files to copy onto drive C:, one per line
#   (a setup that creates DIR/want-cmd-fifo gets Hatari's --cmd-fifo at
#   DIR/cmd-fifo, to inject keys with "hatari-event keypress <scancode>")
#   <name>.res         resolutions to run in, e.g. "low med high"; the test
#                      runs once per resolution and must pass in each
set -euo pipefail
prg="$1"; shift
name="$(basename "$prg" .PRG)"
if [ -f "atari-prg/tests/atari/$name.res" ] && [ -z "${RUN_RES:-}" ]; then
    for res in $(cat "atari-prg/tests/atari/$name.res"); do
        RUN_RES="$res" "$0" "$prg" -r "$res" "$@" || exit 1
    done
    exit 0
fi
src="atari-prg/tests/atari/$name"
out="build/hatari-out/$name${RUN_RES:+-$RUN_RES}"
io="build/hatari-io/$name${RUN_RES:+-$RUN_RES}"
rm -rf "$io"
mkdir -p "$io"
[ -x "$src.teardown" ] && trap '"$src.teardown" "$io"' EXIT
opts=()
[ -x "$src.setup" ] && "$src.setup" "$io"
[ -e "$io/rs232-in" ] && opts+=(--rs232-in "$io/rs232-in" --rs232-out "$io/rs232-out")
# ... and DIR/scc-b-in, Modem 2 (SCC channel B) reads it and writes DIR/scc-b-out
[ -e "$io/scc-b-in" ] && opts+=(--scc-b-in "$io/scc-b-in" --scc-b-out "$io/scc-b-out")
# A setup that builds a floppy image gets it in drive A: (real FDC timing)
[ -e "$io/disk-a.st" ] && opts+=(--disk-a "$io/disk-a.st" --fastfdc off)
[ -f "$src.opts" ] && read -r -a more < "$src.opts" && opts+=("${more[@]}")
# A setup that wants to type into the emulator asks for Hatari's command FIFO
[ -e "$io/want-cmd-fifo" ] && opts+=(--cmd-fifo "$io/cmd-fifo")

files=()
[ -f "$src.files" ] && mapfile -t files < "$src.files"
"$(dirname "$0")/hatari-run.sh" -o "$out" "${opts[@]}" "$@" "$prg" "${files[@]}"
res="$out/RESULT.TXT"
if [ -f "$res" ] && [ "$(tail -n1 "$res" | tr -d '\r')" = PASS ]; then
    if [ -x "$src.check" ] && ! "$src.check" "$io"; then
        echo "$name: FAIL ($src.check)" >&2
        exit 1
    fi
    echo "$name${RUN_RES:+ ($RUN_RES)}: PASS"
else
    echo "$name${RUN_RES:+ ($RUN_RES)}: FAIL" >&2
    [ -f "$res" ] && cat "$res" >&2 || echo "  (no C:\\RESULT.TXT written)" >&2
    exit 1
fi
