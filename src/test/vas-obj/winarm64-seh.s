// arm64 COFF: the unwind codes of every .seh_ directive ("ARM64 exception
// handling", Microsoft), two epilogues, one sharing the prologue's codes
	.text
	.def	every;
	.scl	2;
	.type	32;
	.endef
	.globl	every
	.p2align	2
every:
	.seh_proc every
	sub	sp, sp, #64
	.seh_stackalloc	64
	stp	x29, x30, [sp, #-16]!
	.seh_save_fplr_x	16
	mov	x29, sp
	.seh_set_fp
	add	x29, sp, #2040
	.seh_add_fp	2040
	stp	x29, x30, [sp, #504]
	.seh_save_fplr	504
	sub	sp, sp, #512
	.seh_stackalloc	512
	sub	sp, sp, #4080
	.seh_stackalloc	4080
	sub	sp, sp, #32768
	.seh_stackalloc	32768
	stp	x19, x20, [sp, #16]
	.seh_save_regp	x19, 16
	stp	x27, x28, [sp, #-512]!
	.seh_save_regp_x	x27, 512
	str	x21, [sp, #504]
	.seh_save_reg	x21, 504
	str	x30, [sp, #8]
	.seh_save_reg	lr, 8
	str	x22, [sp, #-256]!
	.seh_save_reg_x	x22, 256
	stp	x23, x30, [sp, #48]
	.seh_save_lrpair	x23, 48
	stp	d8, d9, [sp, #64]
	.seh_save_fregp	d8, 64
	stp	d14, d15, [sp, #-16]!
	.seh_save_fregp_x	d14, 16
	str	d10, [sp, #80]
	.seh_save_freg	d10, 80
	str	d15, [sp, #-8]!
	.seh_save_freg_x	d15, 8
	stp	x21, x22, [sp, #32]
	.seh_save_next
	nop
	.seh_nop
	.seh_endprologue
	cbz	x0, 1f
	.seh_startepilogue
	ldp	x29, x30, [sp], #16
	.seh_save_fplr_x	16
	add	sp, sp, #64
	.seh_stackalloc	64
	.seh_endepilogue
	ret
1:	bl	callee
	.seh_startepilogue
	ldr	d15, [sp], #8
	.seh_save_freg_x	d15, 8
	add	sp, sp, #64
	.seh_stackalloc	64
	.seh_endepilogue
	ret
	.seh_endproc

	.def	handled;
	.scl	3;
	.type	32;
	.endef
	.p2align	2
handled:
	.seh_proc handled
	.seh_handler	__C_specific_handler, @unwind, @except
	stp	x29, x30, [sp, #-16]!
	.seh_save_fplr_x	16
	.seh_endprologue
	cbz	x0, 2f
	bl	callee
	.seh_startepilogue
	ldp	x29, x30, [sp], #16
	.seh_save_fplr_x	16
	.seh_endepilogue
	ret
2:	nop
	.seh_startepilogue
	ldp	x29, x30, [sp], #16
	.seh_save_fplr_x	16
	.seh_endepilogue
	ret
	.seh_handlerdata
	.word	1
	.word	handled@IMGREL
	.text
	.seh_endproc
