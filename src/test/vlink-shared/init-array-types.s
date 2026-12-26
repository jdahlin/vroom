# an executable .init_array of type PROGBITS beside the C file's INIT_ARRAY; a section both executable and writable
	.text
again:	leaq text(%rip), %rdi
	jmp puts@PLT
	.section .rodata.text,"a",@progbits
text:	.asciz "progbits"
	.section .init_array,"awx",@progbits
	.quad again
	.section patched,"ax",@progbits
	.globl patched_code
patched_code:
	ret
	.section patched,"awx",@progbits
	ret
	.section .note.GNU-stack,"",@progbits
