/*
 * The atomic operations GCC and clang call by name on arm64 when a program is for
 * any processor (-moutline-atomics, the default on Linux): one instruction of
 * Armv8.1-A's Large System Extensions where the processor has them, else a loop of
 * load- and store-exclusive.  v++ writes the loop in place; other compilers'
 * objects, those in libc.a too, call these.
 *
 *   __aarch64_<operation><size>_<order>, the size in bytes:
 *   cas (expected, new, address)    the old value; of 16 bytes two registers each
 *   swp (new, address)              the old value
 *   ldadd, ldclr, ldeor, ldset (operand, address)
 *                                   the old value; memory gets +, & ~, ^ and |
 *
 * The orders are relax, acq, rel, acq_rel and sync.  sync is __sync_*'s, a full
 * barrier: the loop needs a `dmb ish` after it, for a store-release does not keep
 * what follows after it.
 *
 * The callers are compiled as for any call (AAPCS64), so x0 to x17 are free here.
 * Written from the names and what callers pass; the instructions are in the Arm
 * Architecture Reference Manual, C6.2.  No libgcc or LLVM source.
 */
	.text
	.arch	armv8-a+lse

	.macro	FUNCTION name
	.globl	\name
	.hidden	\name
	.type	\name, %function
	.p2align 4
\name:
	.cfi_startproc
	hint	#34	/* bti c */
/* to 9 when the processor has no LSE (outline-atomics.c) */
	adrp	x16, __aarch64_have_lse_atomics
	ldrb	w16, [x16, :lo12:__aarch64_have_lse_atomics]
	cbz	w16, 9f
	.endm

	.macro	FUNCTION_END name, barrier
	.if	\barrier
	dmb	ish
	.endif
	ret
	.cfi_endproc
	.size	\name, . - \name
	.endm

/*
 * r: the registers' letter; s: the instructions' size suffix; o, order: the order's
 * letters in the LSE instruction and its name; a, l: those of the load and the store
 */
	.macro	COMPARE_AND_SWAP size, r, s, order, o, a, l, barrier
	FUNCTION __aarch64_cas\size\()_\order
	cas\o\s	\r\()0, \r\()1, [x2]
	ret
9:
	.if	\size == 1
	uxtb	w16, w0
	.elseif	\size == 2
	uxth	w16, w0
	.else
	mov	x16, x0
	.endif
0:	ld\a\()xr\s	\r\()0, [x2]
	cmp	\r\()0, \r\()16
	b.ne	1f
	st\l\()xr\s	w17, \r\()1, [x2]
	cbnz	w17, 0b
1:
	FUNCTION_END __aarch64_cas\size\()_\order, \barrier
	.endm

	.macro	SWAP size, r, s, order, o, a, l, barrier
	FUNCTION __aarch64_swp\size\()_\order
	swp\o\s	\r\()0, \r\()0, [x1]
	ret
9:	mov	x16, x0
0:	ld\a\()xr\s	\r\()0, [x1]
	st\l\()xr\s	w17, \r\()16, [x1]
	cbnz	w17, 0b
	FUNCTION_END __aarch64_swp\size\()_\order, \barrier
	.endm

	.macro	LOAD_AND operation, instruction, size, r, s, order, o, a, l, barrier
	FUNCTION __aarch64_\operation\size\()_\order
	\operation\o\s	\r\()0, \r\()0, [x1]
	ret
9:	mov	x16, x0
0:	ld\a\()xr\s	\r\()0, [x1]
	\instruction	\r\()17, \r\()0, \r\()16
	st\l\()xr\s	w15, \r\()17, [x1]
	cbnz	w15, 0b
	FUNCTION_END __aarch64_\operation\size\()_\order, \barrier
	.endm

	.macro	COMPARE_AND_SWAP_PAIR order, o, a, l, barrier
	FUNCTION __aarch64_cas16_\order
	casp\o	x0, x1, x2, x3, [x4]
	ret
9:	mov	x16, x0
	mov	x17, x1
0:	ld\a\()xp	x0, x1, [x4]
	cmp	x0, x16
	ccmp	x1, x17, #0, eq
	b.ne	1f
	st\l\()xp	w15, x2, x3, [x4]
	cbnz	w15, 0b
	b	2f
/* (two loads are one of 16 bytes only when the store of what they gave succeeds) */
1:	st\l\()xp	w15, x0, x1, [x4]
	cbnz	w15, 0b
2:
	FUNCTION_END __aarch64_cas16_\order, \barrier
	.endm

	.macro	SIZE size, r, s, order, o, a, l, barrier
	COMPARE_AND_SWAP \size, \r, "\s", \order, "\o", "\a", "\l", \barrier
	SWAP	\size, \r, "\s", \order, "\o", "\a", "\l", \barrier
	LOAD_AND ldadd, add, \size, \r, "\s", \order, "\o", "\a", "\l", \barrier
	LOAD_AND ldclr, bic, \size, \r, "\s", \order, "\o", "\a", "\l", \barrier
	LOAD_AND ldeor, eor, \size, \r, "\s", \order, "\o", "\a", "\l", \barrier
	LOAD_AND ldset, orr, \size, \r, "\s", \order, "\o", "\a", "\l", \barrier
	.endm

	.macro	ORDER order, o, a, l, barrier
	SIZE	1, w, "b", \order, "\o", "\a", "\l", \barrier
	SIZE	2, w, "h", \order, "\o", "\a", "\l", \barrier
	SIZE	4, w, "", \order, "\o", "\a", "\l", \barrier
	SIZE	8, x, "", \order, "\o", "\a", "\l", \barrier
	COMPARE_AND_SWAP_PAIR \order, "\o", "\a", "\l", \barrier
	.endm

	ORDER	relax, "", "", "", 0
	ORDER	acq, "a", "a", "", 0
	ORDER	rel, "l", "", "l", 0
	ORDER	acq_rel, "al", "a", "l", 0
	ORDER	sync, "al", "", "l", 1

	.section .note.GNU-stack, "", %progbits
