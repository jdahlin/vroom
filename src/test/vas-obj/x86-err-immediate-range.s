# an immediate or displacement its field does not hold is an error, not cut
	.text
	addq $2147483648, %rax
	addq $4294967296, %rax
	movq $4294967296, (%rbx)
	cmpq $0x1234567890, %rcx
	pushq $4294967296
	testq $2147483648, %rdx
	imulq $2147483648, %rdx, %rdx
	movq 2147483648(%rax), %rcx
	leaq -2147483649(%rax,%rbx), %rcx
	movl %ecx, 4294967296(%rbx)
	shlq $256, %rdx
	shrl $-129, %edx
	int $256
	pshufd $256, %xmm0, %xmm1
