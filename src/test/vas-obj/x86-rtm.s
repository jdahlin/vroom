# x86-64 restricted transactional memory
	.text
	xbegin 1f
	xabort $7
	xabort $255
	xend
1:	xtest
	xbegin 1b
	.intel_syntax noprefix
	xbegin 2f
	xabort 3
2:	xtest
	xend
