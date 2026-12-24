# immediates and displacements at the ends of the fields that hold them, and
# pushw/popw, whose operand is 2 bytes
	.text
f:
	addq $2147483647, %rax
	addq $-2147483648, %rax
	movq $2147483647, %rax
	movq $-2147483648, (%rbx)
	movabsq $0x123456789abcdef0, %rax
	andq $-128, %rcx
	movl $4294967295, %eax
	movb $255, %al
	movb $-128, %al
	movw $65535, %ax
	shlq $63, %rdx
	movq 2147483647(%rax), %rcx
	movq -2147483648(%rax,%rbx,2), %rcx
	movq %rcx, -2147483648
	leal 16(%eax), %ecx
	int $255
	pushq $-2147483648
	pushq $127
	pushw $4660
	pushw $1
	pushw %ax
	popw %r9w
	pushw (%rax)
	popw 8(%rsp)
	jmp 4096
	call 8192
	ret
