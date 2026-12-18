# .cfi_sections .debug_frame with no frame described (libffi's win64.S on Linux): accepted, nothing emitted
	.cfi_sections .debug_frame
	.text
	.globl	f
f:
	ret
