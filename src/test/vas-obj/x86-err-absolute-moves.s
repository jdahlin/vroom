# registers push, pop and movabs do not take
	.text
	push %cs
	push %ds
	pop %ss
	push %xmm0
	pop %xmm1
	push %eax
	push %al
	pushl %eax
	pushq %ax
	popl %fs
	movabsq address, %rcx
	movabsq %rcx, address
	movabsl $1, %eax
	movabsq (%rax), %rax
	movabs %rax, (%rcx)
	movabs %rax, %rcx
	movabsq $1, (%rax)
