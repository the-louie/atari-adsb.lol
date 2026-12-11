| Modem 2 receive at 57600 and 115200: the SCC's channel B "character available"
| interrupt straight into the Iorec ring serial.c reads (TOS layout: buf.l
| at 0, size.w at 4, head.w at 6, tail.w at 8, the last byte written).
| TOS's own handler loses bytes at 115200 on an 8 MHz 68000 (t_modem2).
| Hatari has no SCC receive FIFO: even this handler misses a byte in ~400
| at 115200 there; 57600 is clean.
|
| The interrupt comes one of two ways: vectored (vector 0x64 at 0x190: TOS
| sets WR2 = 0x60, status low) or, as Hatari's Mega STE does it, through
| the level 5 autovector (0x74). There scc_auto5_isr takes it when channel
| B has a character waiting (RR0 bit 0) and passes everything else (the
| other channel, transmit, status) to the handler that was there
| (scc_auto5_old); Hatari's RR2 does not tell the sources apart. Every
| byte waiting in the SCC's 3-byte FIFO is taken before returning.
	.text
	.globl	scc_rx_isr
	.globl	scc_auto5_isr
	.globl	scc_iorec
	.globl	scc_auto5_old

scc_auto5_isr:
	btst	#0,0xffff8c85		| channel B RR0 bit 0: a character waiting?
	bne.s	scc_rx_isr
	move.l	scc_auto5_old,-(%sp)	| not ours: the old handler, as if called directly
	rts

scc_rx_isr:
	movem.l	%d0-%d1/%a0-%a1,-(%sp)
	move.l	scc_iorec,%a0
1:	btst	#0,0xffff8c85		| RR0 bit 0: a character waiting
	beq.s	4f
	nop				| SCC access recovery time
	move.b	0xffff8c87,%d0		| channel B data: clears "available"
	move.w	8(%a0),%d1		| tail + 1, wrapped
	addq.w	#1,%d1
	cmp.w	4(%a0),%d1
	blo.s	2f
	moveq	#0,%d1
2:	cmp.w	6(%a0),%d1		| full: the byte is lost (serial_read notices)
	beq.s	3f
	move.l	(%a0),%a1
	move.b	%d0,0(%a1,%d1.w)
	move.w	%d1,8(%a0)
3:	bra.s	1b
4:	nop
	move.b	#0x38,0xffff8c85	| WR0: reset highest interrupt under service
	movem.l	(%sp)+,%d0-%d1/%a0-%a1
	rte

	.bss
	.even
scc_iorec:
	.space	4
scc_auto5_old:
	.space	4
