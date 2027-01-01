# ,unique,N: sections of one name kept apart by a number (#1877)
	.section .mine,"a",@progbits,unique,1
	.long 1
	.section .mine,"aw",@progbits,unique,2
	.long 2
	.section .mine,"a",@progbits,unique,1
	.long 3
	.section .mine,"a",@progbits
	.long 4
	.section .mrg,"aM",@progbits,4,unique,3
	.long 5
	.section .grp,"aG",@progbits,g,comdat,unique,4
	.long 6
	.section .grp,"aG",@progbits,g,comdat
	.long 7
	.text
f:	ret
	.section .lnk,"ao",@progbits,f,unique,5
	.long 8
	.pushsection .mine,"aw",@progbits,unique,2
	.long 9
	.popsection
	.long 10
