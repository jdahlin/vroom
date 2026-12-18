# .cfi_sections .debug_frame on arm64, = MC's
	.cfi_sections .debug_frame
	.text
f:
	.cfi_startproc
	stp x29, x30, [sp, #-16]!
	.cfi_def_cfa_offset 16
	.cfi_offset 29, -16
	.cfi_offset 30, -8
	ldp x29, x30, [sp], #16
	.cfi_restore 29
	.cfi_def_cfa_offset 0
	ret
	.cfi_endproc
g:
	.cfi_startproc simple
	ret
	.cfi_endproc
