# The smallest number divided by -1, which traps in the host's instruction (llvm-mc 23 dies of it): the quotient
# wraps, the remainder is 0.  Known at once, and only after the layout.
	.data
	.quad -0x8000000000000000/-1
	.quad -0x8000000000000000%-1
	.quad 7/-1
	.quad 7%-1
	.text
a:	jmp c
	.fill 200, 1, 0x90
b:	nop
c:	nop
	.data
	.quad (c - b - 1 - 0x8000000000000000)/-1
	.quad (c - b - 1 - 0x8000000000000000)%-1
