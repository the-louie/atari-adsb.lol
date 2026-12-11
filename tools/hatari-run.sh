#!/usr/bin/env bash
# Run an Atari .PRG headless in Hatari (Mega STE, EmuTOS) and collect what it
# writes to C:.
#
#   tools/hatari-run.sh [-r low|med|high] [-v VBLS] [-o OUTDIR]
#                       [--rs232-in F] [--rs232-out F] [--scc-b-in F] [--scc-b-out F]
#                       [--conout DEV] [--cmd-fifo F]
#                       [--cpuclock 8|16] [--disk-a IMAGE.ST] [--fastfdc on|off]
#                       PROG.PRG [FILE...]
#
# PROG.PRG and each FILE are copied into a fresh GEMDOS drive C:, the program
# autostarts, and Hatari exits after VBLS vertical blanks (50 per emulated
# second; fast-forward runs ~1000/s), or earlier if the program calls
# NatFeats NF_SHUTDOWN (tests do). Afterwards OUTDIR holds the drive's
# contents, so a test reads whatever files the program created.
set -euo pipefail

TOS="${EMUTOS:-$HOME/.local/share/hatari/etos256us.img}"
res=low vbls=1500 out=build/hatari-out
rs=()
while [ $# -gt 0 ]; do
    case "$1" in
        -r) res="$2"; shift 2 ;;
        -v) vbls="$2"; shift 2 ;;
        -o) out="$2"; shift 2 ;;
        --rs232-in|--rs232-out|--scc-b-in|--scc-b-out|--conout|--cmd-fifo|--cpuclock|--disk-a|--fastfdc) rs+=("$1" "$2"); shift 2 ;;
        -*) echo "unknown option $1" >&2; exit 2 ;;
        *) break ;;
    esac
done
[ $# -ge 1 ] || { sed -n '2,11p' "$0" >&2; exit 2; }
[ -f "$TOS" ] || { echo "no TOS image at $TOS (run toolchain/setup-linux.sh)" >&2; exit 1; }

prg="$1"; shift
name="$(basename "$prg" | tr a-z A-Z)"
rm -rf "$out"
mkdir -p "$out"
cp "$prg" "$out/$name"
for f in "$@"; do cp "$f" "$out/$(basename "$f" | tr a-z A-Z)"; done

case "$res" in
    high) disp=(--monitor mono) ;;
    low|med) disp=(--monitor rgb --tos-res "$res") ;;
    *) echo "bad resolution $res" >&2; exit 2 ;;
esac

cfg="$(mktemp -d)"
trap 'rm -rf "$cfg"' EXIT
# With a disk in A:, TOS would boot from it and miss the autostart on C:
case " ${rs[*]} " in
    *" --disk-a "*)
        printf '[HardDisk]\nbBootFromHardDisk = TRUE\n' >"$cfg/boot-c.cfg"
        rs+=(--configfile "$cfg/boot-c.cfg") ;;
esac
# A private HOME keeps Hatari from reading or writing the user's config.
HOME="$cfg" SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
timeout "${HATARI_TIMEOUT:-300}" hatari ${HATARI_EXTRA:-} --machine megaste --tos "$TOS" "${disp[@]}" \
    --harddrive "$out" --auto "C:\\$name" \
    --sound off --fast-forward on --run-vbls "$vbls" --natfeats on \
    --confirm-quit false --statusbar false --drive-led false \
    "${rs[@]}" >"$cfg/log" 2>&1 || {
    rc=$?
    # --run-vbls exits 0; anything else is a real failure.
    cat "$cfg/log" >&2
    exit "$rc"
}
cp "$cfg/log" "$out/hatari.log"
