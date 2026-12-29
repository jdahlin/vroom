/*
 * seh-pad.S for arm64: the landing pads of a frame the unwinder is at (seh-handler.c), entered on the
 * stack below the unwinder's.  A pad reads its function's locals through x29 and the callee-saved
 * registers, and makes room for the arguments of its own calls.
 *
 * The registers are DISPATCHER_CONTEXT's NonVolatileRegisters (winnt.h, DISPATCHER_CONTEXT_NONVOLREG_ARM64):
 * x19 to x29, then d8 to d15, as the frame had them.
 */
	.macro	frame_registers
	ldp	x19, x20, [x1]
	ldp	x21, x22, [x1, #16]
	ldp	x23, x24, [x1, #32]
	ldp	x25, x26, [x1, #48]
	ldp	x27, x28, [x1, #64]
	ldr	x29, [x1, #80]
	ldp	d8, d9, [x1, #88]
	ldp	d10, d11, [x1, #104]
	ldp	d12, d13, [x1, #120]
	ldp	d14, d15, [x1, #136]
	.endm

	.text
/*
 * __vccxx_run_pad (PAD, REGISTERS): a cleanup as a function.  The pad ends in a call of _Unwind_Resume
 * (its argument, the value x0 had at its entry, is the address of the saved registers), which returns
 * from this routine.
 */
	.globl	__vccxx_run_pad
	.def	__vccxx_run_pad; .scl 2; .type 32; .endef
	.p2align 2
__vccxx_run_pad:
	.seh_proc __vccxx_run_pad
	stp	x29, x30, [sp, #-160]!
	.seh_save_fplr_x 160
	stp	x19, x20, [sp, #16]
	.seh_save_regp x19, 16
	stp	x21, x22, [sp, #32]
	.seh_save_regp x21, 32
	stp	x23, x24, [sp, #48]
	.seh_save_regp x23, 48
	stp	x25, x26, [sp, #64]
	.seh_save_regp x25, 64
	stp	x27, x28, [sp, #80]
	.seh_save_regp x27, 80
	stp	d8, d9, [sp, #96]
	.seh_save_fregp d8, 96
	stp	d10, d11, [sp, #112]
	.seh_save_fregp d10, 112
	stp	d12, d13, [sp, #128]
	.seh_save_fregp d12, 128
	stp	d14, d15, [sp, #144]
	.seh_save_fregp d14, 144
	.seh_endprologue
	mov	x9, x0
	frame_registers
	mov	x0, sp
	mov	x1, #0
	br	x9
	.seh_endproc

	.globl	_Unwind_Resume
	.def	_Unwind_Resume; .scl 2; .type 32; .endef
	.p2align 2
_Unwind_Resume:
	mov	sp, x0
	ldp	d14, d15, [sp, #144]
	ldp	d12, d13, [sp, #128]
	ldp	d10, d11, [sp, #112]
	ldp	d8, d9, [sp, #96]
	ldp	x27, x28, [sp, #80]
	ldp	x25, x26, [sp, #64]
	ldp	x23, x24, [sp, #48]
	ldp	x21, x22, [sp, #32]
	ldp	x19, x20, [sp, #16]
	ldp	x29, x30, [sp], #160
	ret

/*
 * __vccxx_enter_pad (PAD, REGISTERS, CAUGHT, SELECTOR): the pad of the function that handles the
 * exception, never returned from: the stack of the function that threw, which the exception object is
 * in, stays in place above it.
 */
	.globl	__vccxx_enter_pad
	.def	__vccxx_enter_pad; .scl 2; .type 32; .endef
	.p2align 2
__vccxx_enter_pad:
	mov	x9, x0
	frame_registers
	mov	x0, x2
	mov	w1, w3
	br	x9
