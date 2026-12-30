	.globl _start
	.text
_start:	leaq t@dtpoff+0x100000000(%rax), %rax
	ret
	.section .tbss,"awT",@nobits
t:	.zero 8
