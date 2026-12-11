| Harness self-test: writes "OK\n" to C:\OUT.TXT using raw GEMDOS traps, so
| it depends on nothing but the assembler and vlink.
	.text
	.globl _start
_start:	clr.w	-(%sp)			| Fcreate(name, 0)
	pea	fname
	move.w	#0x3c,-(%sp)
	trap	#1
	addq.l	#8,%sp
	move.w	%d0,%d3
	pea	msg			| Fwrite(h, 3, msg)
	move.l	#3,-(%sp)
	move.w	%d3,-(%sp)
	move.w	#0x40,-(%sp)
	trap	#1
	lea	12(%sp),%sp
	move.w	%d3,-(%sp)		| Fclose(h)
	move.w	#0x3e,-(%sp)
	trap	#1
	addq.l	#4,%sp
	clr.w	-(%sp)			| Pterm0
	trap	#1

	.data
fname:	.asciz	"C:\\OUT.TXT"
msg:	.ascii	"OK\n"
