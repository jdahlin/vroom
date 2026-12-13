/*
 * __vccxx_run_pad (PAD, CONTEXT *): run a landing pad of a frame the unwinder is passing through
 * (seh-handler.c), as a function on the stack below the unwinder's.  The pad belongs to its
 * function's body: it reads its locals through %rbp and the callee-saved registers, which the
 * frame's CONTEXT holds.  The pad ends in a call of _Unwind_Resume (its argument, the value %rax
 * had at its entry, is the address of the saved registers below), which returns from this routine.
 *
 *	CONTEXT: Rbx 0x90, Rbp 0xa0, Rsi 0xa8, Rdi 0xb0, R12 0xd8 .. R15 0xf0
 */
	.text
	.globl	__vccxx_run_pad
	.def	__vccxx_run_pad; .scl 2; .type 32; .endef
	.p2align 4
__vccxx_run_pad:
	.seh_proc __vccxx_run_pad
	pushq	%rbp
	.seh_pushreg %rbp
	pushq	%rbx
	.seh_pushreg %rbx
	pushq	%rsi
	.seh_pushreg %rsi
	pushq	%rdi
	.seh_pushreg %rdi
	pushq	%r12
	.seh_pushreg %r12
	pushq	%r13
	.seh_pushreg %r13
	pushq	%r14
	.seh_pushreg %r14
	pushq	%r15
	.seh_pushreg %r15
	subq	$40, %rsp
	.seh_stackalloc 40
	.seh_endprologue
	movq	0x90(%rdx), %rbx
	movq	0xa0(%rdx), %rbp
	movq	0xa8(%rdx), %rsi
	movq	0xb0(%rdx), %rdi
	movq	0xd8(%rdx), %r12
	movq	0xe0(%rdx), %r13
	movq	0xe8(%rdx), %r14
	movq	0xf0(%rdx), %r15
	movq	%rsp, %rax
	xorl	%edx, %edx
	jmpq	*%rcx
	.seh_endproc

	.globl	_Unwind_Resume
	.def	_Unwind_Resume; .scl 2; .type 32; .endef
	.p2align 4
_Unwind_Resume:
	/* (the direct lowering passes this runtime function's argument in %rdi, as System V's: it is declared
	   without the Microsoft convention) */
	movq	%rdi, %rsp
	addq	$40, %rsp
	popq	%r15
	popq	%r14
	popq	%r13
	popq	%r12
	popq	%rdi
	popq	%rsi
	popq	%rbx
	popq	%rbp
	retq
