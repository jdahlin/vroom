/*
 * The entry points of vcc's unwinder (unwind.c) and the jump into a frame.
 *
 * Each _Unwind_* function that starts at its caller's frame stores the
 * registers as they are when it returns to its caller into an array of the
 * 17 DWARF registers (rax rdx rcx rbx rsi rdi rbp rsp r8-r15, then the
 * return address) and calls the C function with a pointer to it as its last
 * argument.  The unwinder starts from that state, so it needs no call frame
 * information for this code.
 */
	.text

/* 152 bytes: the 17 registers, 8 for the stack's alignment (entry: rsp = 8 mod 16) */
	.macro CAPTURE
	sub	$152, %rsp
	mov	%rax, 0(%rsp)
	mov	%rdx, 8(%rsp)
	mov	%rcx, 16(%rsp)
	mov	%rbx, 24(%rsp)
	mov	%rsi, 32(%rsp)
	mov	%rdi, 40(%rsp)
	mov	%rbp, 48(%rsp)
	lea	160(%rsp), %rax
	mov	%rax, 56(%rsp)
	mov	%r8, 64(%rsp)
	mov	%r9, 72(%rsp)
	mov	%r10, 80(%rsp)
	mov	%r11, 88(%rsp)
	mov	%r12, 96(%rsp)
	mov	%r13, 104(%rsp)
	mov	%r14, 112(%rsp)
	mov	%r15, 120(%rsp)
	mov	152(%rsp), %rax
	mov	%rax, 128(%rsp)
	.endm

	.macro ENTRY name, target, regs
	.globl	\name
	.type	\name, @function
\name:
	CAPTURE
	mov	%rsp, \regs
	call	\target
	add	$152, %rsp
	ret
	.size	\name, . - \name
	.endm

/* the same for an entry that does not return: the caller has no code after the call */
	.macro ENTRY_NORETURN name, target, regs
	.globl	\name
	.type	\name, @function
\name:
	CAPTURE
	mov	%rsp, \regs
	call	\target
	ud2
	.size	\name, . - \name
	.endm

/* _Unwind_Reason_Code _Unwind_RaiseException(struct _Unwind_Exception *) */
	ENTRY _Unwind_RaiseException, vcc_unwind_raise, %rsi
/* void _Unwind_Resume(struct _Unwind_Exception *): it continues the unwinding or traps */
	ENTRY_NORETURN _Unwind_Resume, vcc_unwind_resume, %rsi
	ENTRY _Unwind_Resume_or_Rethrow, vcc_unwind_resume_or_rethrow, %rsi
/* (exception, stop function, stop argument) */
	ENTRY _Unwind_ForcedUnwind, vcc_unwind_forced, %rcx
/* (trace function, argument) */
	ENTRY _Unwind_Backtrace, vcc_unwind_backtrace, %rdx

/*
 * void vcc_unwind_install(struct _Unwind_Context *): the frame's registers
 * from the context, on the frame's own stack with the landing pad's address
 * pushed, then a return into it.  The slot below the frame's stack pointer
 * is the callee's old return address: nothing live.
 */
	.globl	vcc_unwind_install
	.hidden	vcc_unwind_install
	.type	vcc_unwind_install, @function
vcc_unwind_install:
	mov	56(%rdi), %rsp
	push	128(%rdi)
	mov	0(%rdi), %rax
	mov	8(%rdi), %rdx
	mov	16(%rdi), %rcx
	mov	24(%rdi), %rbx
	mov	32(%rdi), %rsi
	mov	48(%rdi), %rbp
	mov	64(%rdi), %r8
	mov	72(%rdi), %r9
	mov	80(%rdi), %r10
	mov	88(%rdi), %r11
	mov	96(%rdi), %r12
	mov	104(%rdi), %r13
	mov	112(%rdi), %r14
	mov	120(%rdi), %r15
	mov	40(%rdi), %rdi
	ret
	.size	vcc_unwind_install, . - vcc_unwind_install

	.section .note.GNU-stack, "", @progbits
