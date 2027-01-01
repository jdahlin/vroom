// what clang writes of functions that take or return SVE values: the callers
// of two in another object, and one exported.  Built by
//   v++ --target=aarch64-linux-gnu -c variant-pcs.s
	.text
	.globl	exported
	.variant_pcs	exported
	.type	exported, %function
exported:
	stp	x29, x30, [sp, #-16]!
	bl	vectors
	bl	ordinary
	ldp	x29, x30, [sp], #16
	ret
	.size	exported, . - exported
	.variant_pcs	vectors
	.section	.note.GNU-stack,"",%progbits
