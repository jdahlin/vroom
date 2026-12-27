# an assignment repeated, as an inline asm that is inlined twice repeats it
	.text
f:	nop
	.globl f
g:	nop
	.set	d1, f
	.long	d1 - f
	d1 = f
	.set	d1, f + 0
	.long	g - d1
	call	d1
