/*
 * The entry points of vcc's unwinder (unwind.c) on arm64, and the jump into a
 * frame; as unwind-x86_64.S, which says how they work.  The array has 41
 * registers: x0 to x30, sp at 248, the pc at 256, d8 to d15 from 264.
 */
	.text

/* 336 bytes: the 41 registers, and 8 for the stack's alignment */
	.macro CAPTURE
	sub	sp, sp, #336
	stp	x0, x1, [sp, #0]
	stp	x2, x3, [sp, #16]
	stp	x4, x5, [sp, #32]
	stp	x6, x7, [sp, #48]
	stp	x8, x9, [sp, #64]
	stp	x10, x11, [sp, #80]
	stp	x12, x13, [sp, #96]
	stp	x14, x15, [sp, #112]
	stp	x16, x17, [sp, #128]
	stp	x18, x19, [sp, #144]
	stp	x20, x21, [sp, #160]
	stp	x22, x23, [sp, #176]
	stp	x24, x25, [sp, #192]
	stp	x26, x27, [sp, #208]
	stp	x28, x29, [sp, #224]
	add	x9, sp, #336
	stp	x30, x9, [sp, #240]
	str	x30, [sp, #256]
	stp	d8, d9, [sp, #264]
	stp	d10, d11, [sp, #280]
	stp	d12, d13, [sp, #296]
	stp	d14, d15, [sp, #312]
	.endm

	.macro PASS_ON
	mov	x16, x0
	ldp	x0, x1, [sp, #0]
	ldp	x2, x3, [sp, #16]
	ldr	x30, [sp, #240]
	add	sp, sp, #336
	br	x16
	.endm

	.macro ENTRY name, target, regs
	.globl	\name
	.hidden	\name
	.type	\name, %function
	.p2align 2
\name:
	CAPTURE
	mov	\regs, sp
	bl	\target
	cmp	x0, #8
	b.hi	1f
	ldr	x30, [sp, #240]
	add	sp, sp, #336
	ret
1:	PASS_ON
	.size	\name, . - \name
	.endm

/* the same for an entry that does not return: the caller has no code after the call */
	.macro ENTRY_NORETURN name, target, regs
	.globl	\name
	.hidden	\name
	.type	\name, %function
	.p2align 2
\name:
	CAPTURE
	mov	\regs, sp
	bl	\target
	cmp	x0, #8
	b.hi	1f
	brk	#1
1:	PASS_ON
	.size	\name, . - \name
	.endm

	ENTRY _Unwind_RaiseException, vcc_unwind_raise, x1
	ENTRY_NORETURN _Unwind_Resume, vcc_unwind_resume, x1
	ENTRY _Unwind_Resume_or_Rethrow, vcc_unwind_resume_or_rethrow, x1
/* (exception, stop function, stop argument) */
	ENTRY _Unwind_ForcedUnwind, vcc_unwind_forced, x3
/* (trace function, argument) */
	ENTRY _Unwind_Backtrace, vcc_unwind_backtrace, x2

/*
 * void vcc_unwind_install(struct _Unwind_Context *): the frame's registers from the
 * context, then a jump to the landing pad.  The stack pointer last: the context is
 * below it.  x16 and x17 are not the frame's (a linker's veneer may change them at any
 * call), nor x18, the platform's.  The jump is by x17, which a landing pad may be
 * reached by with branch target identification, whichever `bti` it starts with.
 */
	.globl	vcc_unwind_install
	.hidden	vcc_unwind_install
	.type	vcc_unwind_install, %function
	.p2align 2
vcc_unwind_install:
	ldp	d8, d9, [x0, #264]
	ldp	d10, d11, [x0, #280]
	ldp	d12, d13, [x0, #296]
	ldp	d14, d15, [x0, #312]
	ldp	x2, x3, [x0, #16]
	ldp	x4, x5, [x0, #32]
	ldp	x6, x7, [x0, #48]
	ldp	x8, x9, [x0, #64]
	ldp	x10, x11, [x0, #80]
	ldp	x12, x13, [x0, #96]
	ldp	x14, x15, [x0, #112]
	ldr	x19, [x0, #152]
	ldp	x20, x21, [x0, #160]
	ldp	x22, x23, [x0, #176]
	ldp	x24, x25, [x0, #192]
	ldp	x26, x27, [x0, #208]
	ldp	x28, x29, [x0, #224]
	ldp	x30, x16, [x0, #240]
	ldr	x17, [x0, #256]
	ldp	x0, x1, [x0, #0]
	mov	sp, x16
	br	x17
	.size	vcc_unwind_install, . - vcc_unwind_install

	.section .note.GNU-stack, "", %progbits
