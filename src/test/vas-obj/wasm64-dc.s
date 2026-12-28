	.section	.data.d,"",@
	.globl	d
d:
	.dc.a	d
	.dc.a	d+4
	.dc.a	0
	.dc	1, 2
	.dc.b	1
	.dc.w	2
	.dc.l	3
.Lend:
	.size	d, .Lend-d
	.type	d,@object
