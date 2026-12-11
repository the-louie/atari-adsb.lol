#!/usr/bin/env bash
# Set up the Mega STE ADS-B build chain on macOS.
#
# Apple Silicon note: two Homebrews may coexist. The Intel one under
# /usr/local (Rosetta) can still pour old bottles but can no longer build from
# source, because the Xcode Command Line Tools dropped x86_64 libxcrun.
# Install anything that needs building with the native brew at /opt/homebrew.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="$HERE/bin"
mkdir -p "$BIN"

say() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }

ARM_BREW=/opt/homebrew/bin/brew
X86_BREW=/usr/local/bin/brew

say "Installing m68k cross toolchain"
if [ -x "$X86_BREW" ]; then
    "$X86_BREW" install m68k-elf-gcc m68k-elf-binutils
elif [ -x "$ARM_BREW" ]; then
    "$ARM_BREW" install m68k-elf-gcc m68k-elf-binutils
else
    echo "Homebrew not found" >&2; exit 1
fi

say "Installing Hatari (needs the native brew)"
if [ -x "$ARM_BREW" ]; then
    "$ARM_BREW" install hatari
else
    "$X86_BREW" install hatari
fi

say "Building vlink (ELF -> Atari TOS linker)"
# Serial build: vlink's Makefile races under -j and fails silently.
tmp="$(mktemp -d)"
curl -sSL -o "$tmp/vlink.tar.gz" http://sun.hasenbraten.de/vlink/release/vlink.tar.gz
tar xzf "$tmp/vlink.tar.gz" -C "$tmp"
make -C "$tmp/vlink" CC=clang
cp "$tmp/vlink/vlink" "$BIN/vlink"
rm -rf "$tmp"

say "Installing PlatformIO (ESP32 firmware)"
python3 -m pip install --user --upgrade platformio || \
    echo "PlatformIO install failed - only needed for the ESP32 side"

say "Verifying"
m68k-elf-gcc --version | head -1
"$BIN/vlink" -h 2>&1 | head -2
echo
echo "Done. Build with:  make CROSS=m68k-elf-"
