| Program startup for a TOS .PRG. Must be the first object linked: TOS
| starts execution at the first byte of the text segment.
|
| On entry 4(sp) points at our basepage. We give memory we do not need back
| to GEMDOS (Mshrink), put the stack just after the BSS, clear the BSS,
| call main() and hand its return value to Pterm.

	.equ	STACK_SIZE, 32768

	| Basepage offsets
	.equ	P_TLEN, 0x0c
	.equ	P_DLEN, 0x14
	.equ	P_BBASE, 0x18
	.equ	P_BLEN, 0x1c
	.equ	BASEPAGE_SIZE, 0x100

	.text
	.globl	_start
	.globl	_BasePage
_start:
	move.l	4(%sp),%a0
	move.l	%a0,_BasePage

	| Size we keep = basepage + text + data + bss + stack
	move.l	#BASEPAGE_SIZE+STACK_SIZE,%d0
	add.l	P_TLEN(%a0),%d0
	add.l	P_DLEN(%a0),%d0
	add.l	P_BLEN(%a0),%d0
	and.b	#0xfe,%d0
	lea	(%a0,%d0.l),%sp

	move.l	%d0,-(%sp)		| Mshrink(0, basepage, size)
	move.l	%a0,-(%sp)
	clr.w	-(%sp)
	move.w	#0x4a,-(%sp)
	trap	#1
	lea	12(%sp),%sp

	| Clear the BSS; TOS versions differ on whether the loader does.
	move.l	_BasePage,%a0
	move.l	P_BLEN(%a0),%d0
	move.l	P_BBASE(%a0),%a1
	lsr.l	#1,%d0			| BSS length is even (vlink pads)
	bra.s	2f
1:	clr.w	(%a1)+
2:	subq.l	#1,%d0
	bpl.s	1b

	jsr	main

	move.w	%d0,-(%sp)		| Pterm(main's return value)
	move.w	#0x4c,-(%sp)
	trap	#1

	| In .data, not .bss: the BSS clear above would zero it.
	.data
	.even
_BasePage:
	.long	0
