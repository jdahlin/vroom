# CFI directives naming registers without %, short branches, xchg, pextrw
	.text
f:
	.cfi_startproc
	.cfi_offset rbp,-16
	.cfi_offset	%rbx,-24
	.cfi_def_cfa_register rbp
	.cfi_def_cfa rsp, 8
	.cfi_register r12, r13
	.cfi_restore r15
	.cfi_same_value rip
	.cfi_undefined xmm7
	.cfi_rel_offset rax, 8
1:	jrcxz 1b
	jecxz 1b
	loop 1b
	loope 2f
	loopne 2f
	jrcxz 2f
2:
	xchgq %rsi, %rdi
	xchgq %rdi, %rsi
	xchgl %r8d, %ecx
	xchgq %rax, %rcx
	xchgq %rcx, %rax
	xchgw %bx, %cx
	xchgb %bl, %cl
	xchg %rdx, (%rdi)
	xchg (%rdi), %rdx
	pextrw $1, %xmm7, 8(%rdi)
	pextrw $1, %xmm15, (%r9)
	pextrw $1, %xmm7, %eax
	vpextrw $1, %xmm7, 8(%rdi)
	vpextrw $1, %xmm15, (%r9)
	vpextrw $1, %xmm15, %r9d
	.cfi_endproc
