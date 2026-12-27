# .cfi_sections .debug_frame: CIE version 4, absolute FDE pointers (relocations against .debug_frame and .text), = MC's
	.cfi_sections .debug_frame
	.text
	.globl f
f:
	.cfi_startproc
	pushq %rbp
	.cfi_def_cfa_offset 16
	.cfi_offset %rbp, -16
	movq %rsp, %rbp
	.cfi_def_cfa_register %rbp
	popq %rbp
	.cfi_def_cfa %rsp, 8
	ret
	.cfi_endproc
g:
	.cfi_startproc simple
	ret
	.cfi_endproc
