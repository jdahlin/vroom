/*
 * The landing pads of a frame the unwinder is at (seh-handler.c), entered on the stack below the
 * unwinder's.  A pad belongs to its function's body: it reads its locals through %rbp and the
 * callee-saved registers, which the frame's CONTEXT holds (no %xmm: the register allocator keeps
 * nothing in one there).
 *
 *	CONTEXT: Rbx 0x90, Rbp 0xa0, Rsi 0xa8, Rdi 0xb0, R12 0xd8 .. R15 0xf0
 */
	.macro	frame_registers
	movq	0x90(%rdx), %rbx
	movq	0xa0(%rdx), %rbp
	movq	0xa8(%rdx), %rsi
	movq	0xb0(%rdx), %rdi
	movq	0xd8(%rdx), %r12
	movq	0xe0(%rdx), %r13
	movq	0xe8(%rdx), %r14
	movq	0xf0(%rdx), %r15
	.endm

	.text
/*
 * __vccxx_run_pad (PAD, CONTEXT *): a cleanup as a function.  The pad ends in a call of _Unwind_Resume
 * (its argument, the value %rax had at its entry, is the address of the saved registers), which
 * returns from this routine.
 */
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
	subq	$168, %rsp
	.seh_stackalloc 168
	movaps	%xmm6, (%rsp)
	.seh_savexmm %xmm6, 0
	movaps	%xmm7, 16(%rsp)
	.seh_savexmm %xmm7, 16
	movaps	%xmm8, 32(%rsp)
	.seh_savexmm %xmm8, 32
	movaps	%xmm9, 48(%rsp)
	.seh_savexmm %xmm9, 48
	movaps	%xmm10, 64(%rsp)
	.seh_savexmm %xmm10, 64
	movaps	%xmm11, 80(%rsp)
	.seh_savexmm %xmm11, 80
	movaps	%xmm12, 96(%rsp)
	.seh_savexmm %xmm12, 96
	movaps	%xmm13, 112(%rsp)
	.seh_savexmm %xmm13, 112
	movaps	%xmm14, 128(%rsp)
	.seh_savexmm %xmm14, 128
	movaps	%xmm15, 144(%rsp)
	.seh_savexmm %xmm15, 144
	.seh_endprologue
	frame_registers
	movq	%rsp, %rax
	xorl	%edx, %edx
	jmpq	*%rcx
	.seh_endproc

	.globl	_Unwind_Resume
	.def	_Unwind_Resume; .scl 2; .type 32; .endef
	.p2align 4
_Unwind_Resume:
	/* (the lowering passes this runtime function's argument in %rdi, as System V's: it is declared
	   without the Microsoft convention) */
	movq	%rdi, %rsp
	movaps	(%rsp), %xmm6
	movaps	16(%rsp), %xmm7
	movaps	32(%rsp), %xmm8
	movaps	48(%rsp), %xmm9
	movaps	64(%rsp), %xmm10
	movaps	80(%rsp), %xmm11
	movaps	96(%rsp), %xmm12
	movaps	112(%rsp), %xmm13
	movaps	128(%rsp), %xmm14
	movaps	144(%rsp), %xmm15
	addq	$168, %rsp
	popq	%r15
	popq	%r14
	popq	%r13
	popq	%r12
	popq	%rdi
	popq	%rsi
	popq	%rbx
	popq	%rbp
	retq

/*
 * __vccxx_enter_pad (PAD, CONTEXT *, CAUGHT, SELECTOR): the pad of the function that handles the
 * exception, never returned from: the stack of the function that threw, which the exception object is
 * in, stays in place above it.
 */
	.globl	__vccxx_enter_pad
	.def	__vccxx_enter_pad; .scl 2; .type 32; .endef
	.p2align 4
__vccxx_enter_pad:
	frame_registers
	andq	$-16, %rsp
	movq	%r8, %rax
	movl	%r9d, %edx
	jmpq	*%rcx
