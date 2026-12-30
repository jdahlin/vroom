	.globl _start
	.text
_start:	movl %fs:t@tpoff+0x100000000, %eax
	ret
	.section .tbss,"awT",@nobits
t:	.zero 8
