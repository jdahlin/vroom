# TLS and PIC relocation variants, any case, as llvm-mc
# (LLVM's llvm-rtdyld.cpp: asm("leaq LLVMRTDyldTLSSpace@tpoff, %0"))
	.text
	leaq	tls_space@tpoff, %rax
	leaq	tls_space@TPOFF, %rcx
	movq	tls_space@gottpoff(%rip), %rdx
	movq	tls_space@GOTTPOFF(%rip), %rsi
	leaq	tls_space@tlsgd(%rip), %rdi
	leaq	tls_space@tlsld(%rip), %rdi
	leaq	tls_space@dtpoff(%rax), %r8
	movq	data@gotpcrel(%rip), %r9
	call	func@plt
	movq	data@GotPcRel(%rip), %r10
	.section	.tbss,"awT",@nobits
	.globl	tls_space
tls_space:
	.zero	8
