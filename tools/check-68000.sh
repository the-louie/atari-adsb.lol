#!/usr/bin/env bash
# Fail if any given m68k object contains an instruction the 68000 lacks.
# In 68000 mode objdump prints most 68020+ opcodes (mul.l, div.l, bitfield
# ops, new addressing modes) as ".short", but it still decodes some 68020
# forms by name (extb.l, link.l, rtd, cas, chk2/cmp2, pack/unpk), and it
# shows a 32-bit branch (bsr.l = 0x61ff) as a short branch with offset -1,
# so those are caught by their opcode word 0x6Nff. Check all three.
#
# Line-A opcodes (0xA000-0xA00F) are legal: the 68000 traps them to the
# Line-A vector, which TOS implements.
#
# ALLOW_NATFEATS=1 accepts Hatari's NatFeats opcodes (0x7300/0x7301), which
# only test programs may contain: on real hardware they are illegal.
set -euo pipefail
OBJDUMP="${OBJDUMP:-m68k-linux-gnu-objdump}"
cc='ra|sr|hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le'
bf='bfchg|bfclr|bfexts|bfextu|bfffo|bfins|bfset|bftst'
# Mnemonics are matched only in objdump's mnemonic column (after a tab), so
# a branch target such as "bfa <...>" is not mistaken for a bitfield op.
tab=$'\t'
pat=":[[:space:]]6[0-9a-f]ff[[:space:]]|\\.short|${tab}(b($cc)l|extbl|linkl|rtd|cas|cas2l|cas2w|chk2[bwl]|cmp2[bwl]|pack|unpk|$bf|mul[su]l|div[su]ll?)[[:space:]]"
rc=0
for o in "$@"; do
    bad="$("$OBJDUMP" -d -m m68k:68000 "$o" | grep -E "$pat" || true)"
    bad="$(printf '%s' "$bad" | grep -vE '\.short 0xa00[0-9a-f]$' || true)"
    if [ "${ALLOW_NATFEATS:-}" = 1 ]; then
        bad="$(printf '%s' "$bad" | grep -vE '\.short 0x730[01]$' || true)"
    fi
    if [ -n "$bad" ]; then
        echo "$o: not 68000 code:" >&2
        echo "$bad" | head -5 >&2
        rc=1
    fi
done
exit $rc
