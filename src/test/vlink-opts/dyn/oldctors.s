# a constructor the way GCC emitted it before .init_array: refused, unless a startup object
# (crtold.o, assembled from the same file) has such a section too
	.text
start_function:
	ret
	.section .ctors.65435,"aw",@progbits
	.quad start_function
	.section .note.GNU-stack,"",@progbits
