#!/usr/bin/env bash
# Boot dist/HELLO.PRG headless in each resolution and check what it printed
# on the TOS console (Hatari --conout 2 echoes it to the host).
set -euo pipefail
cd "$(dirname "$0")/.."
for res in low med high; do
    want=$(case $res in low) echo "ST Low";; med) echo "ST Medium";; high) echo "ST High";; esac)
    tools/hatari-run.sh -r "$res" -o "build/hatari-out/hello-$res" --conout 2 dist/HELLO.PRG
    if grep -q "Resolution: $want" "build/hatari-out/hello-$res/hatari.log"; then
        echo "hello ($res): PASS"
    else
        echo "hello ($res): FAIL, console output was:" >&2
        grep -a 'Hello\|Resolution' "build/hatari-out/hello-$res/hatari.log" >&2 || true
        exit 1
    fi
done
