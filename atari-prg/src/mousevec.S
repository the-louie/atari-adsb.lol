| The IKBD mouse vector (KBDVECS.mousevec), called from the keyboard
| interrupt with a0 at the packet: the system's handler first (it moves
| the VDI's pointer), then mouse_packet(a0) in mouse.c.
	.text
	.globl	mouse_hook
mouse_hook:
	movem.l	%d0-%d2/%a0-%a2,-(%sp)
	move.l	mouse_old,%a1
	jsr	(%a1)
	move.l	12(%sp),-(%sp)		| the packet: a0 as it came
	jsr	mouse_packet
	addq.l	#4,%sp
	movem.l	(%sp)+,%d0-%d2/%a0-%a2
	rts
