# a .data.rel.ro that is not writable, as in GMP's assembler sources
	.section .data.rel.ro,"a",@progbits
	.globl table
table:
	.long 41
	.section .note.GNU-stack,"",@progbits
