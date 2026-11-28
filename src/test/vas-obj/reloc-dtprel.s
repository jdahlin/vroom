// .reloc R_AARCH64_TLS_DTPREL64: a thread-local's offset, as in debug data
	.section	.tbss,"awT",@nobits
	.globl	x
	.type	x,@object
x:
	.zero	4
	.size	x, 4
	.data
v:
	.xword	0
	.reloc	v, R_AARCH64_TLS_DTPREL64, x
