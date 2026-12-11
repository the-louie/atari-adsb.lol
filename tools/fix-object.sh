#!/usr/bin/env bash
# Prepare a gcc object for vlink -b ataritos:
#  - drop .note.GNU-stack and .comment: the Linux-targeted gcc adds them and
#    the ataritos linker script rejects the note;
#  - mark .rodata* sections writable data. TOS has one data segment and no
#    memory protection; vlink starts that segment with the read-only
#    sections and then warns (warning 22) on every link when it merges the
#    writable .data into it, which would hide real warnings.
set -euo pipefail
OBJCOPY="${OBJCOPY:-m68k-linux-gnu-objcopy}"
OBJDUMP="${OBJDUMP:-m68k-linux-gnu-objdump}"
obj="$1"
args=(-R .note.GNU-stack -R .comment)
for sec in $("$OBJDUMP" -h "$obj" | awk '$2 ~ /^\.rodata/ {print $2}'); do
    args+=(--set-section-flags "$sec=alloc,load,data,contents")
done
"$OBJCOPY" "${args[@]}" "$obj"
