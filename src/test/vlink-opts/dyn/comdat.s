	.section .text.f_comdat,"axG",@progbits,f_comdat,comdat
	.weak f_comdat
	.type f_comdat,@function
f_comdat:
	ret
	.size f_comdat, .-f_comdat
