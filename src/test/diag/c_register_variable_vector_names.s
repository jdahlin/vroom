	.text
	.text
	.globl	f
	.p2align	2
	.type	f,@function
f:
	.cfi_startproc
	stp	x29, x30, [sp, #-16]!
	.cfi_def_cfa_offset 16
	mov	x29, sp
	.cfi_def_cfa w29, 16
	.cfi_offset w30, -8
	.cfi_offset w29, -16
	sub	sp, sp, #16
.LBB14_0:
	str	x0, [sp, #8]
	mov	x0, #0x400
	strh	w0, [sp, #6]
	ldrsh	x0, [sp, #6]
	ldr	x1, [sp, #8]
	strh	w0, [x1]
.LBB14_1:
.LBB14_2:
	mov	sp, x29
	ldp	x29, x30, [sp], #16
	ret
	.cfi_endproc
.Lfe20:
	.size	f, .Lfe20-f
	.section	".note.GNU-stack","",@progbits
