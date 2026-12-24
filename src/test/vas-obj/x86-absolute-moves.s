# %fs and %gs pushed and popped, and the accumulator's moves with a whole 64-bit address
	.text
	push %fs
	push %gs
	pop %fs
	pop %gs
	pushq %fs
	popq %gs
	pushw %fs
	popw %fs
	pushw %gs
	popw %gs
	pushw %ax
	popq %r12
	movabsq 0x100000000, %rax
	movabs 0x100000000, %rax
	movabsl 0x100000000, %eax
	movabsw 0x100000000, %ax
	movabsb 0x100000000, %al
	movabsb %al, 0x100000000
	movabsw %ax, 0x100000000
	movabsl %eax, 0x100000000
	movabsq %rax, 0x100000000
	movabs %al, address
	movabsb %al, address
	movabsq address, %rax
	movabsq address+8, %rax
	movabsq %fs:0x100000000, %rax
	movabs $1, %rcx
	movabsq $address, %r9
	movq 0x123456789a, %rax
	movl 0x123456789a, %eax
	movw 0x123456789a, %ax
	movb 0x123456789a, %al
	mov 0x123456789a, %eax
	mov %al, 0x123456789a
	movq %rax, 0x123456789a
	movq %fs:0x123456789a, %rax
	movq 0xffffffff, %rax
	movq 0x80000000, %rax
	movq 0x7fffffff, %rax
	movq -1, %rax
	movq address, %rax
	movl %eax, address
	movq 0x7fffffff, %rcx
