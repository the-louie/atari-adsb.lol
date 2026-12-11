#!/usr/bin/env bash
# Set up the Mega STE ADS-B build chain on Linux (Debian), without root.
#
#   m68k cross GCC --(ELF .o)--> vlink -b ataritos --> ADSB.PRG
#
# We build the Atari code -ffreestanding -nostdlib, so a plain
# gcc-m68k-linux-gnu is fine: only its m68k code generation is used, never
# its libc or Linux targeting.
#
# No sudo on the build box: the .debs are fetched with `apt-get download` and
# unpacked into $PREFIX (default ~/.local). The binutils there link against
# private libbfd/libopcodes, so their RUNPATH is patched to find them.
# Hatari runs headless here for automated tests (tools/hatari-run.sh) under
# EmuTOS; interactive emulation happens on a separate Windows machine.
set -euo pipefail

PREFIX="${PREFIX:-$HOME/.local}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

say() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }

for tool in apt-get dpkg-deb cc make curl unzip python3; do
    command -v "$tool" >/dev/null || { echo "missing: $tool" >&2; exit 1; }
done

say "Fetching m68k cross GCC packages"
( cd "$tmp" && apt-get download \
    binutils-m68k-linux-gnu cpp-14-m68k-linux-gnu cpp-m68k-linux-gnu \
    gcc-14-m68k-linux-gnu gcc-14-m68k-linux-gnu-base gcc-m68k-linux-gnu \
    libgcc-14-dev-m68k-cross patchelf \
    hatari libsdl2-compat libsdl3-0 libcapstone5 libdecor-0-0 \
    libsamplerate0 libsndio7.0 libpipewire-0.3-0t64 )

say "Unpacking into $PREFIX"
mkdir -p "$tmp/root" "$PREFIX"
for d in "$tmp"/*.deb; do dpkg-deb -x "$d" "$tmp/root"; done
patchelf="$tmp/root/usr/bin/patchelf"
for b in "$tmp"/root/usr/bin/m68k-linux-gnu-*; do
    [ -L "$b" ] && continue
    "$patchelf" --set-rpath '$ORIGIN/../lib/x86_64-linux-gnu' "$b"
done
rm -f "$patchelf" "$tmp"/root/usr/share/man/man1/patchelf*
cp -a "$tmp/root/usr/." "$PREFIX/"

# hatari is not relocatable like gcc: run it through a wrapper that points
# the loader at the libraries unpacked beside it.
mkdir -p "$PREFIX/libexec"
mv "$PREFIX/bin/hatari" "$PREFIX/libexec/hatari.bin"
cat > "$PREFIX/bin/hatari" <<'WRAP'
#!/bin/sh
# Runs the unpacked Debian hatari against the libraries unpacked beside it.
P="$(dirname "$(readlink -f "$0")")/.."
L="$P/lib/x86_64-linux-gnu"
LD_LIBRARY_PATH="$L:$L/sdl2-compat${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" exec "$P/libexec/hatari.bin" "$@"
WRAP
chmod +x "$PREFIX/bin/hatari"

say "Fetching EmuTOS 1.4 (256k, Mega STE) for headless tests"
curl -sSL -o "$tmp/emutos.zip" \
    https://downloads.sourceforge.net/project/emutos/emutos/1.4/emutos-256k-1.4.zip
mkdir -p "$PREFIX/share/hatari"
unzip -o -j -q "$tmp/emutos.zip" emutos-256k-1.4/etos256us.img -d "$PREFIX/share/hatari"

say "Building vlink (ELF -> Atari TOS linker)"
# vlink's Makefile races under -j; build it serially.
curl -sSL -o "$tmp/vlink.tar.gz" http://sun.hasenbraten.de/vlink/release/vlink.tar.gz
tar xzf "$tmp/vlink.tar.gz" -C "$tmp"
make -C "$tmp/vlink" CC=cc
cp "$tmp/vlink/vlink" "$PREFIX/bin/vlink"

say "Installing PlatformIO (ESP32 firmware) in a venv"
venv="$PREFIX/share/platformio-venv"
python3 -m venv "$venv"
"$venv/bin/pip" install -q --upgrade platformio
ln -sf "$venv/bin/pio" "$PREFIX/bin/pio"
ln -sf "$venv/bin/platformio" "$PREFIX/bin/platformio"

say "Verifying"
export PATH="$PREFIX/bin:$PATH"
m68k-linux-gnu-gcc --version | head -1
vlink -h 2>&1 | head -1
pio --version
hatari --version 2>&1 | head -1 || true  # exits 1 after printing

cat <<EOF

Done. Make sure $PREFIX/bin is on PATH, then build with:

    make CROSS=m68k-linux-gnu-
EOF
