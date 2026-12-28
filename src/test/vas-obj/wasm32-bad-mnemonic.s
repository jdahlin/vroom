# vas-obj-flags: -Wa,--no-type-check
	.functype	f () -> (i32)
	.section	.text.f,"",@
	.globl	f
	.type	f,@function
f:
	.functype	f () -> (i32)
	i32.cnst	1
	end_function
